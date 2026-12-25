# The seam: the HTTP calls the component makes to ESPHome's web_server, against
# a fake that speaks its REST shapes, through Moonraker's real HttpClient.
#
#   MOONRAKER_PATH=~/moonraker uv run --no-project --with pytest --with tornado \
#       --with importlib_metadata python -m pytest moonraker/test_smartsovol.py

import asyncio
import base64
import os
import sys
from urllib.parse import unquote

import pytest
from tornado.httpserver import HTTPServer
from tornado.testing import bind_unused_port
from tornado.web import Application, RequestHandler

sys.path.insert(0, os.path.expanduser(
    os.environ.get("MOONRAKER_PATH", "~/moonraker")))
from moonraker.components.http_client import HttpClient  # noqa: E402

import smartsovol  # noqa: E402

AUTH = "Basic " + base64.b64encode(b"user:secret").decode()
OPS = {("switch", "Drying", "turn_on"): "start",
       ("switch", "Drying", "turn_off"): "stop",
       ("number", "Target temperature", "set"): "set_temp",
       ("number", "Fan speed", "set"): "set_fan",
       ("number", "Remaining time", "set"): "set_remaining"}


class FakeDryer:
    def __init__(self, outcome="ok"):
        self.outcome = outcome
        self.posts = []
        self.count = 4
        self.states = {
            ("text_sensor", "Last command"): "4 stop ok",
            ("text_sensor", "State"): "drying",
            ("sensor", "Chamber temperature"): "48.2 °C",
            ("sensor", "Humidity"): "23.5 %",
            ("number", "Target temperature"): "50 °C",
            ("number", "Fan speed"): "100 %",
            ("number", "Remaining time"): "312 min",
        }
        self.pending = 0

    def get(self, key):
        if key == ("text_sensor", "Last command") and self.pending:
            self.pending -= 1
            if not self.pending:
                self.states[key] = self.states[key].replace(
                    "pending", self.outcome)
        return self.states.get(key)

    def post(self, key, params):
        self.posts.append((*key, params))
        if key in OPS:
            self.count += 1
            self.states[("text_sensor", "Last command")] = (
                "%d %s pending" % (self.count, OPS[key]))
            self.pending = 2


class Rest(RequestHandler):
    def initialize(self, dryer):
        self.dryer = dryer

    def prepare(self):
        if self.request.headers.get("Authorization") != AUTH:
            self.set_status(401)
            self.finish()

    def get(self, url):
        domain, name = unquote(url).split("/")
        state = self.dryer.get((domain, name))
        if state is None:
            return self.send_error(404)
        self.write({"id": "%s/%s" % (domain, name), "value": state,
                    "state": state})

    def post(self, url):
        if "Content-Length" not in self.request.headers:
            return self.send_error(411)
        domain, name, action = unquote(url).split("/")
        self.dryer.post((domain, name, action),
                        {k: self.get_argument(k)
                         for k in self.request.arguments})


class Server:
    def __init__(self):
        self.methods = {}
        self.console = []

    def lookup_component(self, name):
        assert name == "http_client"
        return HttpClient(self)

    def get_server(self):
        return self

    def register_remote_method(self, name, callback):
        self.methods[name] = callback

    def send_event(self, event, message):
        assert event == "server:gcode_response"
        self.console.append(message)

    def error(self, message, code=400):
        return RuntimeError(message)


class Config:
    def __init__(self, server, **options):
        self.server, self.options = server, options

    def get_server(self):
        return self.server

    def get(self, key, default=None):
        return self.options.get(key, default)

    getfloat = lambda self, key, default, above: self.options.get(key, default)

    def load_template(self, key, default):
        value = self.get(key, default)
        return type("Template", (), {"render": lambda _: value})()


def call(method, dryer=None, config=None, **kwargs):
    """Invoke a remote method as Klipper would; return the console lines."""
    async def run():
        server = Server()
        sock, port = bind_unused_port()
        http = HTTPServer(Application(
            [(r"/(.*)", Rest, {"dryer": dryer or FakeDryer()})]))
        http.add_socket(sock)
        options = {"address": "127.0.0.1:%d" % port, "username": "user",
                   "password": "secret", "timeout": 2., **(config or {})}
        smartsovol.load_component(Config(server, **options))
        try:
            await server.methods["smartsovol_" + method](**kwargs)
        finally:
            http.stop()
        return server.console
    return asyncio.run(run())


def test_start_sets_the_profile_then_turns_drying_on_once():
    dryer = FakeDryer()
    console = call("start", dryer, temp_c="60", minutes=360., fan_pct=100)
    assert dryer.posts == [
        ("number", "Start temperature", "set", {"value": "60"}),
        ("select", "Start duration", "set", {"option": "6 h"}),
        ("number", "Start fan", "set", {"value": "100"}),
        ("switch", "Drying", "turn_on", {}),
    ]
    assert console == ["// Dryer: start 60C 6h fan 100%: ok"]


@pytest.mark.parametrize("method, kwargs, post, line", [
    ("stop", {}, ("switch", "Drying", "turn_off", {}), "// Dryer: stop: ok"),
    ("set", {"field": "temp_c", "value": "55"},
     ("number", "Target temperature", "set", {"value": "55"}),
     "// Dryer: target 55C: ok"),
    ("set", {"field": "fan_pct", "value": 70},
     ("number", "Fan speed", "set", {"value": "70"}), "// Dryer: fan 70%: ok"),
    ("set", {"field": "remaining_min", "value": 90},
     ("number", "Remaining time", "set", {"value": "90"}),
     "// Dryer: remaining 90 min: ok"),
])
def test_single_commands(method, kwargs, post, line):
    dryer = FakeDryer()
    assert call(method, dryer, **kwargs) == [line]
    assert dryer.posts == [post]


@pytest.mark.parametrize("outcome, line", [
    ("busy", "!! Dryer: stop: refused (busy)"),
    ("unknown", "!! Dryer: stop: no answer from the dryer, result unknown"),
    ("pending", "!! Dryer: stop: sent, but no result after 1s"),
])
def test_outcome_other_than_ok(outcome, line):
    assert call("stop", FakeDryer(outcome), {"timeout": 1}) == [line]


def test_status():
    assert call("status") == [
        "// Dryer: drying, chamber 48.2 °C, humidity 23.5 %, target 50 °C, "
        "fan 100 %, 312 min left"]


@pytest.mark.parametrize("config, expected", [
    ({"password": "wrong"}, "wrong web_server username or password"),
    ({"address": "127.0.0.1:1"}, "cannot reach http://127.0.0.1:1 ("),
])
def test_http_failure_reaches_the_console(config, expected):
    [line] = call("stop", config=config)
    assert line.startswith("!! Dryer: stop: " + expected)


GOOD = {"temp_c": 50, "minutes": 360, "fan_pct": 100}


@pytest.mark.parametrize("method, kwargs, complaint", [
    ("start", {**GOOD, "temp_c": 35}, "temperature"),
    ("start", {**GOOD, "temp_c": 75}, "temperature"),
    ("start", {**GOOD, "temp_c": 52}, "temperature"),
    ("start", {**GOOD, "temp_c": "hot"}, "temperature"),
    ("start", {**GOOD, "minutes": 420}, "duration"),
    ("start", {**GOOD, "minutes": 90}, "duration"),
    ("start", {**GOOD, "fan_pct": 0}, "fan"),
    ("start", {**GOOD, "fan_pct": 55}, "fan"),
    ("start", {}, "temperature"),
    ("set", {"field": "remaining_min", "value": 0}, "remaining"),
    ("set", {"field": "remaining_min", "value": 5761}, "remaining"),
    ("set", {"field": "remaining_min", "value": 1.5}, "remaining"),
    ("set", {"field": "humidity", "value": 10}, "field must be"),
])
def test_bad_input_sends_nothing(method, kwargs, complaint):
    dryer = FakeDryer()
    [line] = call(method, dryer, **kwargs)
    assert line.startswith("!! Dryer: %s: %s" % (method, complaint))
    assert dryer.posts == []
