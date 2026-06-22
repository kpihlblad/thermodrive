# Sweep results — 48h × (food × UA) grid

**Setup:** NORMAL mode (0–32 h, ~0.5 door events/h) → QUIET mode (32–48 h, max 2 door events).  
**Target runtime:** 30 min (deviation plot reference).  
**Event mix:** 60% small air-exchange (5–15 kJ), 30% medium (15–40 kJ), **10% warm-item** (0.5–2 kg @ 18–22°C, persistent thermal load).  
**QUIET override:** Compressor ON at 3000 RPM when T_box > 5.5°C, OFF < 4.5°C.  
**Fan rule:** ON when compressor ON, or gradient > 1.2°C, or T_box − T_evap > 5°C.  
**UA:** fixed per run.

| Food | UA | T_box | T_evap | Med run | Duty | Fan | kWh |
|------|-----|-------|--------|---------|------|-----|-----|
| 1 kg | 1.5 | 4.1°C | −2.4°C | 19.1m | 46% | 59% | 0.97 |
| 1 kg | 2.5 | 4.3°C | −4.5°C | **30.4m** ✓ | 67% | 83% | 1.60 |
| 1 kg | 3.0 | 4.4°C | −5.5°C | 36.0m | 76% | 90% | 1.93 |
| 10 kg | 1.5 | 4.6°C | −2.3°C | 26.0m | 47% | 56% | 1.10 |
| 10 kg | 2.5 | 4.8°C | −4.5°C | 35.6m | 67% | 78% | 1.73 |
| 10 kg | 3.0 | 4.9°C | −5.5°C | 59.3m | 79% | 88% | 2.02 |

## Realistic disturbance model

Three types of door events with realistic probabilities:

| Type | % | Heat | Mechanism |
|------|---|------|-----------|
| Quick grab | 60% | 5–15 kJ instant | Air exchange |
| Loading | 30% | 15–40 kJ instant | Larger air exchange + opening time |
| Warm item | 10% | 0.5–2 kg @ 20°C persistent | Beer/food added; cools via k=5 W/K to bottom zone over ~30 min |

Warm pool tracked separately: `Q = k_eq · (T_pool − T_zone0)`. Item temperature decays toward zone temp; bottom zone gets the heat. Visualized as orange marker (item added) + orange trace (pool T).
