// secrets.example.h - copy this file to secrets.h and fill in your values.
//
// secrets.h is listed in .gitignore, so your project URL and key stay out of
// the repository. config.h includes it automatically when it exists.
#pragma once

// The carrier's data APN. Hologram Hyper uses "hologram".
#define CELLULAR_APN "hologram"

// Supabase -> Project Settings -> API -> Project URL, plus the function path.
#define SUPABASE_INGEST_URL "https://YOUR-PROJECT-REF.supabase.co/rest/v1/rpc/report"

// The publishable key (or the legacy anon key). Never the secret key.
#define SUPABASE_KEY "sb_publishable_REPLACE_ME"

// Shown in the database and in emails. Keep it short, no spaces.
#define DEVICE_NAME "tracker"
