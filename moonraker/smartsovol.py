# SmartSovol: drive the Sovol SH01 dryer from Klipper macros, through the
# web_server REST API of the ESPHome bridge. No MQTT broker needed.
#
# Install as moonraker/components/smartsovol.py (see install.sh).
#
# [smartsovol]
# address: smartsovol.local   # host, host:port or http://...
# username:                   # web_server basic auth; templates such as
# password:                   #   {secrets.smartsovol.password} work
# timeout: 15                 # seconds to wait for the dryer's answer

from __future__ import annotations

import asyncio
import logging
from urllib.parse import quote, urlencode

DURATIONS_H = (1, 2, 3, 4, 5, 6, 8, 10, 12, 18, 24, 32, 48, 72, 96)

# input: (values the dryer accepts, what to say about any other value)
INPUTS = {
    "temp_c": (range(40, 71, 5), "temperature must be 40-70 C in steps of 5"),
    "minutes": (tuple(h * 60 for h in DURATIONS_H),
                "duration must be one of %s hours"
                % " ".join(map(str, DURATIONS_H))),
    "fan_pct": (range(10, 101, 10), "fan must be 10-100 % in steps of 10"),
    "remaining_min": (range(1, 5761), "remaining time must be 1-5760 minutes"),
}

# settable field: (number entity, "Last command" op, console label)
SETTABLE = {
    "temp_c": ("Target temperature", "set_temp", "target {}C"),
    "fan_pct": ("Fan speed", "set_fan", "fan {}%"),
    "remaining_min": ("Remaining time", "set_remaining", "remaining {} min"),
}

POLL_INTERVAL = .3


class DryerError(Exception):
    """A failure worth one line in the console."""


def parse(field, value):
    allowed, message = INPUTS[field]
    try:
        number = float(value)
    except (TypeError, ValueError):
        raise DryerError(message) from None
    if number not in allowed:
        raise DryerError(message)
    return int(number)


def path(domain, name, action=None, **params):
    # ESPHome addresses entities by name, not object_id
    url = "/%s/%s" % (domain, quote(name))
    if action is not None:
        url += "/" + action
    if params:
        url += "?" + urlencode(params, quote_via=quote)
    return url


class SmartSovol:
    def __init__(self, config):
        self.server = config.get_server()
        address = config.get("address", "smartsovol.local").rstrip("/")
        self.base_url = address if "://" in address else "http://" + address
        self.username = config.load_template("username", "").render()
        self.password = config.load_template("password", "").render()
        self.timeout = config.getfloat("timeout", 15., above=0.)
        self.http = self.server.lookup_component("http_client")
        # The dryer takes one command at a time
        self.lock = asyncio.Lock()
        for name in ("start", "stop", "set", "status"):
            self.server.register_remote_method(
                "smartsovol_" + name, getattr(self, name))

    # ----- remote methods, called from Klipper macros -----

    async def start(self, temp_c=None, minutes=None, fan_pct=None):
        def build():
            temp = parse("temp_c", temp_c)
            mins = parse("minutes", minutes)
            fan = parse("fan_pct", fan_pct)
            # The Start entities send nothing; turning Drying on sends them all
            # to the dryer as one command.
            return "start %dC %dh fan %d%%" % (temp, mins // 60, fan), "start", [
                path("number", "Start temperature", "set", value=temp),
                path("select", "Start duration", "set",
                     option="%d h" % (mins // 60)),
                path("number", "Start fan", "set", value=fan),
                path("switch", "Drying", "turn_on"),
            ]
        await self._command("start", build)

    async def stop(self):
        def build():
            return "stop", "stop", [path("switch", "Drying", "turn_off")]
        await self._command("stop", build)

    async def set(self, field=None, value=None):
        def build():
            if field not in SETTABLE:
                raise DryerError("field must be one of " + " ".join(SETTABLE))
            entity, op, label = SETTABLE[field]
            number = parse(field, value)
            return label.format(number), op, [
                path("number", entity, "set", value=number)]
        await self._command("set", build)

    async def status(self):
        try:
            state = await self._state("text_sensor", "State")
            chamber = await self._state("sensor", "Chamber temperature")
            humidity = await self._state("sensor", "Humidity")
            line = "%s, chamber %s, humidity %s" % (state, chamber, humidity)
            if state == "drying":
                line += ", target %s, fan %s, %s left" % (
                    await self._state("number", "Target temperature"),
                    await self._state("number", "Fan speed"),
                    await self._state("number", "Remaining time"))
            elif state == "fault":
                line += ", error code %s" % (
                    await self._state("sensor", "Error code"))
            self._console("// Dryer: " + line)
        except DryerError as e:
            self._console("!! Dryer: status: %s" % e)
        except Exception:
            logging.exception("smartsovol: status failed")
            self._console("!! Dryer: status failed, see moonraker.log")

    # ----- ESPHome REST -----

    async def _command(self, name, build):
        label = name
        try:
            label, op, posts = build()
            async with self.lock:
                before = (await self._last_command())[0]
                for url in posts:
                    await self._request("POST", url)
                outcome = await self._outcome(before, op)
            if outcome == "ok":
                self._console("// Dryer: %s: ok" % label)
            elif outcome == "unknown":
                raise DryerError("no answer from the dryer, result unknown")
            else:
                raise DryerError("refused (%s)" % outcome)
        except DryerError as e:
            self._console("!! Dryer: %s: %s" % (label, e))
        except Exception:
            logging.exception("smartsovol: %s failed", label)
            self._console("!! Dryer: %s: failed, see moonraker.log" % label)

    async def _last_command(self):
        # "<counter> <op> <outcome>", empty before the first command
        parts = (await self._state("text_sensor", "Last command")).split()
        return parts if len(parts) == 3 else [None, None, None]

    async def _outcome(self, before, op):
        loop = asyncio.get_running_loop()
        deadline = loop.time() + self.timeout
        while True:
            count, last_op, outcome = await self._last_command()
            if count != before and last_op == op and outcome != "pending":
                return outcome
            if loop.time() >= deadline:
                raise DryerError("sent, but no result after %gs" % self.timeout)
            await asyncio.sleep(POLL_INTERVAL)

    async def _state(self, domain, name):
        response = await self._request("GET", path(domain, name))
        return str(response.json()["state"])

    async def _request(self, method, url):
        auth = {}
        if self.password:
            auth = {"basic_auth_user": self.username,
                    "basic_auth_pass": self.password}
        # ESPHome rejects a POST without Content-Length, hence the empty body
        response = await self.http.request(
            method, self.base_url + url, body="" if method == "POST" else None,
            connect_timeout=5., request_timeout=5., **auth)
        if response.status_code == 401:
            raise DryerError("wrong web_server username or password")
        if response.status_code == 404:
            raise DryerError("bridge has no %s, check its firmware" % url)
        try:
            response.raise_for_status()
        except Exception as e:
            raise DryerError("cannot reach %s (%s)"
                             % (self.base_url, e.__cause__ or e)) from None
        return response

    def _console(self, message):
        # Straight to Mainsail/Fluidd/KlipperScreen. A RESPOND through Klipper
        # would wait behind whatever G-code is running.
        logging.info("smartsovol: %s", message)
        self.server.send_event("server:gcode_response", message)


def load_component(config):
    return SmartSovol(config)
