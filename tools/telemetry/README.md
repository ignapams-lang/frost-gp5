# Usage report collectors

## Default: free public counters (no account, nothing to set up)

`TELEMETRY_URL` in web/telemetry.js points at https://abacus.jasoncameron.dev/frost-gp5-usage, a free counting
service with no sign-up. Each browser that said yes adds 1, once, to: `people`, `fw-<version>` (and `fw-other` for a
version not in `FIRMWARE_VERSIONS`), `fx-<effect id>` (the effect is in one of its presets) and `on-<effect id>`
(switched on in one). No id, preset names or anything else leaves the browser. The counts are public.

Read them on the website's `stats.html` (people, firmware, effects ranking, Download CSV). It reads about 200
counters slowly, because the service allows 30 requests per 10 seconds; it takes about a minute.

Add each new firmware version to `FIRMWARE_VERSIONS` when it is released, or it shows as "other".

## Other: Frost usage collector (Google Sheets)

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

## Simpler: a Google Form (works from a phone)

No Apps Script needed. The website can post the report as the one answer of a Google Form.

1. At forms.google.com, make a form with one **Paragraph** question (any title, e.g. "report").
2. In Settings, leave "Collect email addresses" and "Limit to 1 response" off, so nobody has to sign in.
3. In Responses, link it to a new spreadsheet.
4. Put the form's `.../formResponse` address in `TELEMETRY_URL` and the question's `entry.N` id in `TELEMETRY_FIELD`
   (web/telemetry.js), bump the site version, publish.

Each answer is one line: `v1|id|website|firmware|storage|slots|presets|effects in presets (;)|effects switched on (;)`.
A tab with one row per person (newest report wins) and the counts:

    Latest!A1:  =ARRAYFORMULA(SORTN(SORT(FILTER({IFERROR(SPLIT('Form responses 1'!B2:B,"|",FALSE,FALSE)),'Form responses 1'!A2:A},'Form responses 1'!B2:B<>""),10,FALSE),9^9,2,2,TRUE))
    People:     =COUNTA(Latest!B:B)
    Firmware:   =QUERY(Latest!A:J,"select Col4, count(Col2) where Col2 is not null group by Col4 order by count(Col2) desc label Col4 'Firmware', count(Col2) 'People'",0)
    Effects:    =QUERY(FLATTEN(ARRAYFORMULA(IFERROR(SPLIT(Latest!H:H,";")))),"select Col1, count(Col1) where Col1 is not null group by Col1 order by count(Col1) desc label Col1 'Effect', count(Col1) 'People'",0)
