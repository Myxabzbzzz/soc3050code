# docs — what is handed in

| File | What |
|---|---|
| `report.pdf` | the final report, handbook B4 (8 pages); source `report.html` |
| `slide.pdf`, `slide.png` | the one demo slide: requirement / limit / measured / pass; source `slide.html` |
| `img/` | OLED screenshots taken by wokwi-cli |
| `logs/host_tests.txt` | `sh host/run.sh` output, 26 checks |
| `logs/wokwi_60s_autopilot.txt` | 62 s of autopilot, `stats`, `health`, `hang display` |
| `logs/wokwi_no_oled_spin.txt` | the OLED removed from the diagram, then `spin app` |
| `logs/wokwi_template_steer_30s.txt` | the template, for comparison |

PDFs are printed from the HTML with headless Chrome:
`chrome --headless --no-pdf-header-footer --print-to-pdf=report.pdf report.html`.
