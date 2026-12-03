# docs — what is handed in

| File | What |
|---|---|
| `report.pdf` | the final report, handbook B4 (8 pages); source `report.html` |
| `slide.pdf`, `slide.png` | the one demo slide: requirement / limit / measured / pass; source `slide.html` |
| `img/` | OLED screenshots taken by wokwi-cli: title, playing, win, game over |
| `logs/host_tests.txt` | `sh host/run.sh` output, 35 checks |
| `logs/wokwi_64s_robot.txt` | 64 s of the robot playing (one game, won), `stats`, `health`, `hang display` |
| `logs/wokwi_human_game_over.txt` | A to start, B held, then no hands until GAME OVER, `stats` |
| `logs/wokwi_257s_soak.txt` | 257 s without a reset: 200 s of the robot (4 wins, 12 bombs dodged, no life lost), then keys, `stats`, `health` |
| `logs/wokwi_no_oled_spin.txt` | the OLED removed from the diagram, then `spin app` |
| `logs/wokwi_template_steer_30s.txt` | the template, for comparison |

PDFs are printed from the HTML with headless Chrome:
`chrome --headless --no-pdf-header-footer --print-to-pdf=report.pdf report.html`.
