# Where output goes

The add-in writes **into the Revit project**, plus its own log and report files.

| What | Where |
|---|---|
| Rebar | Revit Rebar elements. Mark = bar mark, Comments = `Pour: <id>` |
| Run summary, warnings, failed bars | The *RC Detailer* dialog after **Detail rebar** (first 20 failed bars, marked `[FAILED]`) |
| Clash, cover and lap-fit findings | Rebar selected after the run, shown red and orange in the 3D view `RCD Clashes` |
| Sheets and views | `RCD-<id>` sheets and `RCD <view>` views (**Make sheets**) |
| Pour recipe, standard, your edits, run state | Stored inside the `.rvt` file, saved with the project |
| Model JSON | The file you choose in **Export model** |
| Engine errors | The *&lt;command&gt; failed* dialog: `Detailing engine error (<status>): <message>`, with **Report this problem** |
| Log of every run | `%LOCALAPPDATA%\RcDetailer\logs\rcd-<date>.log` (kept 30 days) |
| Problem reports | `%LOCALAPPDATA%\RcDetailer\reports\rcd-report-*.zip` (report, logs, model JSON) |
| Revit's own record | Revit journal files: `%LOCALAPPDATA%\Autodesk\Revit\Autodesk Revit 2025\Journals\` (newest `journal.*.txt`) |
