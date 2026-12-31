# Reading Society journals: Python or Rust (#2892)

[Issue #2892](https://github.com/kaifaty/GothicAI/issues/2892), part of #2875. **Decision:** the day report reads journals and marks as a stream in Python. Its peak memory falls from 495 to 203 MB. No Rust: the journals are 6 % of the command.

## How it was measured

The private export of NEWWORLD (1,053 NPCs) with `data/society/social_config.json`, seed 1, seven days, as the report runs it: 14 runs and 14 journals of 0.3–10.6 MB. dev-ubuntu (Ryzen 9 9955HX), system Python 3.14.4, shared queue, old and new in turn. "Ready journals" replaces the simulator with a script that hands over the finished runs, so only the report is timed. Memory is the largest process of the command, the simulator included.

| Command | Version | Runs | Time, median | Range | Peak memory |
|---|---|---:|---:|---:|---:|
| Day report, ready journals | before | 5 | 6.31 s | 5.94–6.43 | 495 MB |
| | after | 5 | 4.27 s | 4.10–4.34 | 203 MB |
| Day report with the simulator | before | 3 | 22.40 s | 22.08–23.74 | 495 MB |
| | after | 3 | 19.94 s | 19.86–20.82 | 203 MB |
| Needs report, ready journals of 1 and 7 days | before | 3 | 0.16 s | 0.16 | 50 MB |
| | after | 3 | 0.15 s | 0.14–0.15 | 29 MB |
| Critical hours of a month, 31.7 MB journal | before | 2 | 0.53 s | 0.52–0.54 | 372 MB |
| | after | 2 | 0.38 s | 0.37–0.39 | 58 MB |

## What changed

- **Journals.** `read_journal` keeps the file's bytes and unpacks the records anew on every pass. A record takes 24 bytes instead of about 300 as a tuple in a list. The measures of anchor and standing time go over the journal once instead of collecting it per NPC for each question.
- **Marks.** The largest cost was not the journal. The two pairs of `society-marks.csv`, 322 and 346 MB for the week, were split into fields line by line and the protected NPCs' rows were kept. They are now compared as they are read.
- **What is left.** Of the 203 MB about 140 are the shortest paths the choice checks remember and 35 the journals.

`society_parity.py` already kept only the events it needs and was not changed.

## Rust

A prototype read a journal through a 64 KB buffer in one pass and printed the same measures: critical seconds, anchor time, activity changes, standing time and social counts. Its numbers matched on all 14 journals.

| 14 journals | Time |
|---|---:|
| Streaming Python | 1.23 s |
| Rust, with the start of each process | 0.09 s |

That is 1.1 s of the 19.9 s command, and the choice checks would still need the journal in Python. Moving those as well would mean a second copy of the rules, walks and masks in Rust. All of the report's own work is 4.3 s; the rest is the simulator. The prototype was not kept in the repository.

## The same answers

- `day-report.json` and `day-report.md` are the same byte for byte on ready journals. With the simulator the JSON differs only in the measured times of a day.
- `needs.json` and `needs.md` are the same byte for byte. The month's critical hours and seconds are the same.
- Accepted versions stay as they were: 3 and 5–8 in the day report, 3 in the needs report, 1–2 in parity.
- A journal cut inside a record or its header fails with the same message as before in both reports.
