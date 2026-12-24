> English translation of [docs/FILAMENT_DRYING_RESEARCH_RU.md](../../firmware/hc32/docs/FILAMENT_DRYING_RESEARCH_RU.md) from Sovol_SH01mod @ c88a029. The Russian original is authoritative.

# Filaments and drying modes: research for profiles

Research dated **26.10.2026**. This is the source reference for choosing profiles.
After the research the owner approved nine names and the controls;
[1.5.0](PROFILES_1_5.md) was implemented, confirmed by the owner and accepted as stable.
The proposals and the
approval section below reflect the research stage; the approved 1.5.0 list is what currently applies.
The current confirmed baseline is [1.5.0](../../firmware/hc32/docs/BASELINE_1_5_0_RU.md).

At the owner's request, **material types are compared without tying a profile to a brand**.
Manufacturer documentation is used as the source of the numbers. Special compositions
are covered by Custom within the device's capabilities.

## How to read the table

Temperature refers to the air during drying, time to drying the filament before printing.
Nozzle, bed, part annealing and model cooling parameters are not included in these numbers.
The ranges summarize the recommendations reviewed and do not define any permissible
"temperature/time" pair: a lower temperature is not necessarily compatible with the minimum time.
These are practical guidelines, not a statistically established standard for the polymer.

**The only temperature filtering criterion is the chamber limit of 70 °C.**
Time does not exclude a material: future profiles and menus can be extended with the required
durations, including ones shorter than the 6 hours in the 1.4.1 menu. The 96-hour limit is not
evidence that long drying at 70 °C substitutes for a required 80–150 °C.

- **Suitable**: the modes reviewed include an ordinary option within 70 °C.
- **Conditional**: the family has substantially different modes; at 70 °C only
  particular compositions are suitable. A general profile must explicitly carry this limit of applicability.
- **Above the limit**: the listed modes exceed 70 °C; we do not offer a universal profile
  for our dryer. An exceptional composition with a permitted low
  temperature can use Custom.

Checking the specific composition and the heat resistance of the spool itself remains necessary.
The applicability classification and proposed presets are a conclusion for our project,
not statements by manufacturers about the Sovol SH01.

## Extended table

### Materials with modes within 70 °C

| No. | Filament type | Temperature guideline, °C | Time, h | Applicability / explanation | Sources |
|---|---|---:|---:|---|---|
| 1 | PLA, rPLA | 45–50 | 3–6 | Suitable | [Prusa][prusa], [Fillamentum][fill] |
| 2 | PLA+, Pro, Tough, Matte | 45–65 | 4–6 | Suitable, but the designation does not define a single composition; some Tough grades require 65 °C | [Polymaker Matte][matte], [3DXTECH][3dx] |
| 3 | PLA Silk / Satin | 40–50 | about 4 | Suitable; gentle mode for decorative compositions | [Fiberlogy][fiber], [3DXTECH][3dx] |
| 4 | PLA Wood / Woodfill | 45–50 | 2–6 | Suitable | [Prusa][prusa], [Fillamentum][fill] |
| 5 | PLA-CF | 65 | about 4 | Suitable for the composite reviewed; do not automatically merge with ordinary PLA | [3DXTECH][3dx] |
| 6 | PETG, rPETG | 55–65 | 4–6 | Suitable | [Prusa][prusa], [Fillamentum][fill], [3DXTECH][3dx] |
| 7 | PETG-CF | about 65 | 3–4 | Suitable for the compositions reviewed | [Fiberon][fiberon], [3DXTECH][3dx] |
| 8 | PCTG | 60–70 | 4–12 | Suitable; for example, 70 °C/6–8 h or 65 °C/8–12 h | [Fiberlogy][fiber], [3D-Fuel][pctg] |
| 9 | TPU, common 85A–95A | 60–65 | 4–8 | Suitable for the ordinary low-temperature mode; there are TPUs that require 80–100 °C | [Prusa][prusa], [Polymaker TPU][tpu], [Fillamentum][fill] |
| 10 | PVB | 45 | 8 | Suitable | [Prusa][prusa] |
| 11 | BVOH | 50–60 | 4 or more; depends on composition | Suitable; for the mode reviewed 50 °C/4 h is enough, we do not suggest exceeding 60 °C without grounds | [Fiberlogy][fiber], [BCN3D][bvoh] |
| 12 | PVA | 45–70 | 4–12 and more | Conditional: especially wide spread; 45 °C/>10 h and 65 °C/4 h refer to different compositions | [eSUN][pva], [3DXTECH][3dx] |
| 13 | HIPS | about 70, if drying is needed | about 3 | Suitable; some compositions need no pre-drying at all | [Fillamentum][fill], [3DXTECH][3dx] |
| 14 | PEBA | about 70 | about 5 | Suitable for the composition reviewed | [Fillamentum][fill] |
| 15 | PP-CF / PP-GF | 65–70 | 2–4 | Suitable for the composites reviewed | [Prusa][prusa], [3DXTECH][3dx] |

### Borderline families: a low-temperature variant exists

| No. | Filament type | Temperature guideline, °C | Time, h | What it means for the SH01 | Sources |
|---|---|---:|---:|---|---|
| 16 | ABS | 60–80 | 2–6 | Conditional; 70 °C/6 h is directly supported, but does not replace 80 °C modes for all ABS | [Fiberlogy][fiber], [Polymaker ABS][abs], [Fillamentum][fill] |
| 17 | ASA | 70–80 | 2–8 | Conditional; there is a 70 °C/7 h mode, and there is 80 °C | [Polymaker ASA][asa], [Prusa][prusa], [Fillamentum][fill] |
| 18 | PA12, unfilled | 70–80 | about 4 | Conditional; the 70 °C/4 h mode is confirmed but is not common to all nylons | [Fiberlogy PA12][pa12], [3DXTECH][3dx] |
| 19 | PET-CF | 70–100 | 4–12 | Conditional; some compositions permit 70–80 °C, others require 100 °C | [Raise3D][petraise], [eSUN PET-CF][petesun], [Fiberon PET-CF][petcf] |
| 20 | CPE / CPE HT | 60–75 | 4–5 | Conditional: the name CPE covers various copolyesters | [Fiberlogy][fiber], [Fillamentum][fill] |

### Modes beyond the chamber's capabilities

| No. | Filament type | Temperature guideline, °C | Time, h | Decision for the profile list | Sources |
|---|---|---:|---:|---|---|
| 21 | CPE-CF | about 75 | about 5 | Above the limit | [Fillamentum][fill] |
| 22 | ABS-CF / ABS-GF | about 80 | about 4 | Above the limit in the modes reviewed | [3DXTECH][3dx] |
| 23 | ASA-CF | about 80 | about 4 | Above the limit in the mode reviewed | [3DXTECH][3dx] |
| 24 | TPE, particular compositions other than ordinary TPU | about 80 | about 2 | Above the limit; TPE is a broad family, not a single profile | [Fillamentum][fill] |
| 25 | PP, unfilled, composition reviewed | about 80 | about 2 | Above the limit of this mode; low need for drying | [Fillamentum][fill] |
| 26 | PA6 | about 90 | 4–6, longer when saturated | We exclude a universal profile | [3DXTECH][3dx] |
| 27 | CoPA / PA6-66 | 80–90 | 4–6 | Above the limit | [Polymaker CoPA][copa], [3DXTECH][3dx] |
| 28 | PA11-CF | about 90 | about 6 | Above the limit | [Prusa][prusa] |
| 29 | PA6-CF / PA6-GF | 90–100 | 4–10 | Above the limit | [3DXTECH][3dx], [Fiberon][fiberon] |
| 30 | PA12-CF / PA12-GF | 80–100 | 4–10 | Above the limit; do not carry the neat PA12 mode over to the composite | [Fiberlogy][fiber], [3DXTECH][3dx], [Fiberon][fiberon] |
| 31 | PA612-CF | about 100 | about 10 | Above the limit | [Fiberon PA612][pa612] |
| 32 | PC | 80–120 | 4 or more | Above the limit | [3DXTECH][3dx] |
| 33 | PC Blend / PC-CF | 85–120 | 4–5 and more | Above the limit | [Prusa][prusa], [3DXTECH][3dx] |
| 34 | PC/ABS | 80–120 | 4–6 and more | Above the limit | [Fillamentum][fill], [3DXTECH][3dx] |
| 35 | PPA-CF | 100–120 | 8–12 | Above the limit; range from the guide reviewed | [Creality][ppa] |
| 36 | PPS | about 110 | about 4 | Above the limit | [3DXTECH][3dx] |
| 37 | PPS-CF | about 100 | about 10 | Above the limit | [Fiberon PPS-CF][ppscf] |
| 38 | PEI 1010 | about 150 | 4–8 | Above the limit | [Prusa][prusa], [3DXTECH][3dx] |
| 39 | PEI 9085 | about 130 | 4–6 | Above the limit | [3DXTECH][3dx] |
| 40 | PEEK, PEEK-CF/GF | about 150 | 3 or more | Above the limit in the modes reviewed | [3DXTECH][3dx] |
| 41 | PEKK, PEKK-CF | about 120 | 6–8 | Above the limit | [3DXTECH][3dx] |
| 42 | PES | about 120 | about 4 | Above the limit | [3DXTECH][3dx] |
| 43 | PSU | about 150 | about 8 | Above the limit | [3DXTECH][3dx] |
| 44 | PPSU | about 150 | about 8 | Above the limit | [3DXTECH][3dx] |

## Proposal for the first list

Below is **our proposal of starting values**, not a separate manufacturer's table.
We keep borderline ABS/ASA with the 70 °C limit. We retain the ability to edit parameters:
a profile quickly sets the starting numbers, Custom covers special compositions.

| Profile | Proposal | Basis for the choice |
|---|---|---|
| PLA | 45 °C / 6 h | Gentle published mode |
| PETG | 60 °C / 6 h | Working starting point within the 55–65 °C range |
| PCTG | 65 °C / 8 h | Lower bound of the published 65 °C/8–12 h mode |
| TPU | 60 °C / 6 h | Published mode for ordinary TPU |
| ABS | 70 °C / 6 h | Confirmed mode within the chamber limit |
| ASA | 70 °C / 8 h | Our rounding of the 70 °C/7 h mode; not yet tested as a profile |
| Custom | Manual temperature and time | Special compositions; temperature stays within 40–70 °C |

Extending the list is discussed separately:

| Additional profile | Possible starting value | Priority for discussion |
|---|---|---|
| SILK | 40 °C / 4 h | A separate gentle mode is useful |
| WOOD | 45 °C / 6 h | Clear name; numbers match PLA |
| PVB | 45 °C / 8 h | Differs in time and purpose |
| BVOH | 50 °C / 4 h | Soluble supports; separate mode |
| PVA | 45 °C / 12 h | Only a low-temperature starting point; wide spread of compositions |
| PA12 | 70 °C / 4 h | Only for compositions for which a 70 °C mode is acceptable |
| PEBA | 70 °C / 5 h | Rare, but fits within the chamber's capabilities |
| HIPS | 70 °C / 3 h | Low need; can be left to Custom |
| PP-CF/GF | 70 °C / 4 h | Rare; do not mix with a general profile for all PP |

PLA-CF and PETG-CF technically fit into the candidate list, but a separate general
CF/GF profile is not needed: the base polymer is what matters. We do not propose separate profiles for colors,
Glitter/Marble/Metal/Glow without a differing mode.
We do not include PA6, PC and high-temperature engineering materials in the normal menu.
PET-CF and CPE we leave to Custom for now because of the spread of requirements within the name.

## What to agree on before implementation

1. The final short list and starting numbers; the table above does not approve them automatically.
2. Profile durations and manual selection: time **is not grounds for exclusion**.
   The current 6/8/10/12/18/24/32/48/72/96 h can be extended with short values.
3. A comprehensible display of names on the factory four-digit segment LCD.
   Full SILK/Custom cannot be promised before readable abbreviations/scrolling are chosen.
4. Start of countdown: 1.4.1 counts from start; drying instructions refer to the working
   temperature. Accounting for warm-up is a separate decision for a future version.
5. The fan remains a common manual setting for now. PWM percentages for our blower
   cannot be derived from manufacturers' tables: "Fan OFF/100%" in a TDS often means
   cooling of the printed part, not circulation in the dryer.

## Primary sources and limits of verification

The official tables, product pages and technical data sheets below were reviewed.
The Fillamentum PDF was additionally checked against the image of the table. For Creality PPA-CF
the numbers are available in the indexed fragment of the official page; the web
tool does not extract its full text. Aggregators, reseller shops and forums do not serve
as a basis for numbers. No physical drying cycles of these materials on our SH01 were carried out as part of the
research. The ranges are not a guarantee for any brand.

- [Prusa: Drying filament][prusa] — PLA, PETG, TPU, PVB, composites, engineering materials.
- [Fiberlogy: FAQ][fiber] — low-temperature and decorative compositions, ABS, CPE, PCTG, BVOH.
- [Fillamentum: recommendations, revision 12.10.2023, PDF][fill] — minimum times and temperatures.
- [3DXTECH: current drying table][3dx] — ordinary and engineering filaments; the drying modes were used, not the old table of maximum temperatures.
- [Polymaker: ABS TDS][abs], [ASA][asa], [TPU95][tpu], [Matte PLA][matte], [CoPA][copa].
- [3D-Fuel: PCTG][pctg], updated 14.10.2026.
- [Fiberlogy: PA12][pa12].
- [BCN3D: BVOH tips][bvoh] — 60 °C limit. Another BCN3D page gives 70 °C/4 h; because of the contradiction, for a general preset we use the Fiberlogy low-temperature basis of 50 °C/4 h.
- [eSUN: PVA][pva], [eSUN: PET-CF TDS][petesun].
- [Raise3D: PET-CF TDS, 01.2023][petraise].
- [Fiberon: overview of compositions][fiberon], [PET-CF TDS][petcf], [PA612-CF TDS][pa612], [PPS-CF TDS][ppscf].
- [Creality: drying guide][ppa].

[prusa]: https://help.prusa3d.com/article/drying-filament_332086
[fiber]: https://fiberlogy.com/en/faq-2/
[fill]: https://fillamentum.com/wp-content/uploads/2023/10/Recommendation-for-filament-processing_drying_EN_12102023.pdf
[3dx]: https://www.3dxtech.com/pages/filament-drying-instructions
[abs]: https://wiki.polymaker.com/polymaker-products/more-about-our-products/documents/technical-data-sheets/abs-asa/polylite-tm-abs
[asa]: https://shop.polymaker.com/collections/asa-filament
[tpu]: https://shop.polymaker.com/products/polyflex-tpu95
[matte]: https://wiki.polymaker.com/polymaker-products/polymaker-filaments/panchroma-tm/panchroma-tm-matte-pla
[copa]: https://polymaker.com/product/polymide-copa
[pctg]: https://support.3dfuel.com/hc/en-us/articles/44227409816727-Drying-and-Storing-Pro-PCTG
[pa12]: https://fiberlogy.com/en/filaments/nylon-en/nylon-pa12-en/
[bvoh]: https://support.bcn3d.com/knowledge/bvoh-tips
[pva]: https://www.esun3d.com/pva-product
[petesun]: https://www.esun3d.com/uploads/PET-CF-TDS.pdf
[petraise]: https://s1.raise3d.com/2023/02/Raise3D-Industrial-PET-CF_TDS_V2.pdf
[fiberon]: https://fiberon.polymaker.com/
[petcf]: https://fiberon.polymaker.com/wp-content/uploads/TDS_FIBERON-PET-CF17_V1.0_EN-1.pdf
[pa612]: https://fiberon.polymaker.com/wp-content/uploads/TDS_FIBERON-PA612-CF15_V1.1_EN.pdf
[ppscf]: https://fiberon.polymaker.com/wp-content/uploads/TDS_FIBERON-PPS-CF10_V1.1_EN.pdf
[ppa]: https://wiki.creality.com/en/filament-drying
