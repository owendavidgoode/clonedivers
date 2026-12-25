CREATE TABLE squad_presence (
  player TEXT PRIMARY KEY COLLATE NOCASE,
  updated_utc TEXT NOT NULL,
  platform TEXT NOT NULL,
  launcher_version TEXT NOT NULL,
  mode TEXT NOT NULL DEFAULT '',
  perf_tier TEXT NOT NULL DEFAULT '',
  match_hash TEXT NOT NULL DEFAULT '',
  optional_mask TEXT NOT NULL DEFAULT '',
  director_mode TEXT NOT NULL DEFAULT 'standard',
  status TEXT NOT NULL DEFAULT 'lobby'
);
CREATE INDEX squad_presence_updated ON squad_presence(updated_utc DESC);
