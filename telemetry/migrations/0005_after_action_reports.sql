ALTER TABLE squad_sessions ADD COLUMN director_mode TEXT NOT NULL DEFAULT 'standard';
ALTER TABLE squad_sessions ADD COLUMN missions_started INTEGER;
ALTER TABLE squad_sessions ADD COLUMN missions_completed INTEGER;
ALTER TABLE squad_sessions ADD COLUMN squad_size INTEGER;
ALTER TABLE squad_sessions ADD COLUMN flight_recorder_tag TEXT NOT NULL DEFAULT '';
