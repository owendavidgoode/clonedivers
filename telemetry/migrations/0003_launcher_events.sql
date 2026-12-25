CREATE TABLE launcher_events (
  id TEXT PRIMARY KEY,
  received_utc TEXT NOT NULL,
  player TEXT NOT NULL,
  platform TEXT NOT NULL,
  launcher_version TEXT NOT NULL,
  operation TEXT NOT NULL,
  outcome TEXT NOT NULL,
  error_class TEXT NOT NULL DEFAULT '',
  summary TEXT NOT NULL DEFAULT '',
  match_hash TEXT NOT NULL DEFAULT '',
  mode TEXT NOT NULL DEFAULT '',
  perf_tier TEXT NOT NULL DEFAULT '',
  gpu TEXT NOT NULL DEFAULT '',
  ram_gb REAL,
  duration_sec INTEGER
);
CREATE INDEX launcher_events_received ON launcher_events(received_utc DESC);
CREATE INDEX launcher_events_outcome_time ON launcher_events(outcome, received_utc DESC);
