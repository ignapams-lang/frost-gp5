# Frost usage collector (Google Sheets)

The website can send, only with the person's yes and at most once a week per browser, an anonymous
report: which effects the presets on the pedal use, the pedal's firmware version (7E 1E) and the
website's version (`web/telemetry.js`). This folder is the free collector: a Google Sheet with a
small Apps Script that keeps one row per browser and a Summary sheet.

What is sent: a random id made in the browser (to count each browser once), the website version,
the firmware version, the storage version and slot count, how many presets there are, and for each
effect found its number, its name, in how many presets it is and in how many it is switched on.
Not sent: preset names, AMP models, cabinets, knob values, anything about the person. Google sees
the visitor's IP address when the report arrives, as for any request; the sheet does not keep it.

## Set it up (once)

1. Make a new Google Sheet, for example "Frost usage".
2. In it: Extensions > Apps Script. Replace the editor's code with `Code.gs`, save.
3. Choose the function `setup` and press Run. Allow the script to edit this spreadsheet.
   The sheets "Summary" and "Reports" appear.
4. Deploy > New deployment > type "Web app". Execute as: Me. Who has access: Anyone. Deploy.
   Copy the Web app URL (it ends in `/exec`). Opening it in a browser shows
   "Frost usage collector: running".
5. Put that URL in `TELEMETRY_URL` in `web/telemetry.js`, bump the site version and publish the
   website. Until then the website asks nobody and sends nothing.

## Reading it

- Summary: people (browsers) in all and active in the last 30 days, people per firmware version,
  and the effects ranked by how many people have them in a preset (and switched on).
- Reports: one row per browser, its newest report. File > Download > CSV gives the raw data.

A change to `Code.gs` needs Deploy > Manage deployments > Edit > New version, or the old code keeps
answering. The URL is public: anyone could post made-up reports. The script accepts only
well-formed ones and keeps one row per id, which is enough for a hobby project.
