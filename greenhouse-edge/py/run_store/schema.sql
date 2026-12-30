-- Run database, one file per run: runs/<profile>/<yyyymmdd-hhmmss>/run.sqlite
-- Bump SCHEMA_VERSION in run_store/store.py on any change here.
-- v2: spray.frame_id and spray.target nullable (headless season runs).
-- lesion_id in frame-level tables (gt_lesion, detection, spray, spray_hit) has no foreign key:
-- replay runs (lesion_schedule.json) have no lesion rows.

CREATE TABLE meta (
    key   TEXT PRIMARY KEY,
    value TEXT NOT NULL
);

CREATE TABLE run (
    run_id           INTEGER PRIMARY KEY CHECK (run_id = 1),
    started_at       TEXT NOT NULL,            -- ISO 8601, local time with offset
    profile          TEXT NOT NULL,
    policy           TEXT NOT NULL,            -- no_spray | oracle | detector | ...
    seed             INTEGER NOT NULL,
    disease_settings TEXT NOT NULL,            -- JSON
    git_commit       TEXT
);

-- Leaves (static) --------------------------------------------------------------

CREATE TABLE plant (
    plant_id INTEGER PRIMARY KEY
);

CREATE TABLE leaf (
    leaf_id   INTEGER PRIMARY KEY,             -- Custom Stencil value, 1..255
    plant_id  INTEGER NOT NULL REFERENCES plant (plant_id),
    area_mm2  REAL NOT NULL CHECK (area_mm2 > 0),
    mm_per_uv REAL NOT NULL CHECK (mm_per_uv > 0)
);

-- Disease state (world_model) ----------------------------------------------------

CREATE TABLE lesion (
    lesion_id        INTEGER PRIMARY KEY,
    leaf_id          INTEGER NOT NULL REFERENCES leaf (leaf_id),
    u                REAL NOT NULL CHECK (u BETWEEN 0 AND 1),
    v                REAL NOT NULL CHECK (v BETWEEN 0 AND 1),
    infected_day     INTEGER NOT NULL,
    parent_lesion_id INTEGER REFERENCES lesion (lesion_id)  -- NULL for seeded lesions
);

CREATE TABLE lesion_day (
    sim_day   INTEGER NOT NULL,
    lesion_id INTEGER NOT NULL REFERENCES lesion (lesion_id),
    stage     TEXT NOT NULL CHECK (stage IN ('latent', 'active', 'controlled')),
    radius_mm REAL NOT NULL CHECK (radius_mm >= 0),
    area_mm2  REAL NOT NULL CHECK (area_mm2 >= 0),
    protected INTEGER NOT NULL CHECK (protected IN (0, 1)),
    PRIMARY KEY (sim_day, lesion_id)
);

CREATE TABLE leaf_day (
    sim_day           INTEGER NOT NULL,
    leaf_id           INTEGER NOT NULL REFERENCES leaf (leaf_id),
    diseased_area_mm2 REAL NOT NULL CHECK (diseased_area_mm2 >= 0),
    active_area_mm2   REAL NOT NULL CHECK (active_area_mm2 >= 0),
    severity          REAL NOT NULL CHECK (severity BETWEEN 0 AND 1),
    dead              INTEGER NOT NULL CHECK (dead IN (0, 1)),
    PRIMARY KEY (sim_day, leaf_id)
);

-- What the robot saw and did -----------------------------------------------------

CREATE TABLE frame (
    frame_id   INTEGER PRIMARY KEY,
    sim_day    INTEGER NOT NULL,
    sim_time_s REAL NOT NULL,
    pose       TEXT NOT NULL                   -- JSON, RGB optical frame in world
);

CREATE TABLE gt_lesion (
    frame_id  INTEGER NOT NULL REFERENCES frame (frame_id),
    lesion_id INTEGER NOT NULL,
    x_min REAL NOT NULL, y_min REAL NOT NULL, x_max REAL NOT NULL, y_max REAL NOT NULL,
    size_px   INTEGER NOT NULL,
    PRIMARY KEY (frame_id, lesion_id)
);

CREATE TABLE detection (
    detection_id      INTEGER PRIMARY KEY,
    frame_id          INTEGER NOT NULL REFERENCES frame (frame_id),
    x_min REAL NOT NULL, y_min REAL NOT NULL, x_max REAL NOT NULL, y_max REAL NOT NULL,
    score             REAL NOT NULL,
    label             TEXT NOT NULL,
    matched_lesion_id INTEGER                  -- GT lesion with IoU >= 0.5, else NULL
);

CREATE TABLE spray (
    command_id       INTEGER PRIMARY KEY,
    sim_day          INTEGER NOT NULL,
    frame_id         INTEGER REFERENCES frame (frame_id),  -- NULL in headless runs (no frames)
    target_lesion_id INTEGER,
    target           TEXT,                     -- JSON [x, y, z], world, meters; NULL in headless runs
    duration_s       REAL NOT NULL,
    ok               INTEGER CHECK (ok IN (0, 1)),  -- NULL until the result arrives
    detail           TEXT
);

CREATE TABLE spray_hit (
    command_id INTEGER NOT NULL REFERENCES spray (command_id),
    lesion_id  INTEGER NOT NULL,
    PRIMARY KEY (command_id, lesion_id)
);

CREATE INDEX lesion_day_lesion ON lesion_day (lesion_id);
CREATE INDEX leaf_day_leaf ON leaf_day (leaf_id);
CREATE INDEX frame_day ON frame (sim_day);
CREATE INDEX gt_lesion_lesion ON gt_lesion (lesion_id);
CREATE INDEX detection_frame ON detection (frame_id);
CREATE INDEX spray_day ON spray (sim_day);
CREATE INDEX spray_hit_lesion ON spray_hit (lesion_id);

-- Daily views ----------------------------------------------------------------------

CREATE VIEW day_summary AS
SELECT
    d.sim_day,
    SUM(d.stage = 'latent')                                  AS n_latent,
    SUM(d.stage = 'active')                                  AS n_active,
    SUM(d.stage = 'controlled')                              AS n_controlled,
    COALESCE(SUM(d.area_mm2), 0.0)                           AS total_area_mm2,
    COALESCE(SUM(CASE WHEN d.stage = 'active' THEN d.area_mm2 END), 0.0) AS active_area_mm2,
    (SELECT COUNT(*) FROM lesion l WHERE l.infected_day = d.sim_day)   AS new_infections,
    (SELECT COUNT(*) FROM spray s WHERE s.sim_day = d.sim_day)         AS sprays,
    (SELECT COALESCE(SUM(s.duration_s), 0.0) FROM spray s WHERE s.sim_day = d.sim_day) AS spray_seconds
FROM lesion_day d
GROUP BY d.sim_day;

CREATE VIEW plant_day AS
SELECT
    ld.sim_day,
    l.plant_id,
    SUM(ld.diseased_area_mm2)               AS diseased_area_mm2,
    SUM(ld.active_area_mm2)                 AS active_area_mm2,
    SUM(ld.diseased_area_mm2) / SUM(l.area_mm2) AS severity,
    SUM(ld.dead)                            AS leaves_dead
FROM leaf_day ld
JOIN leaf l ON l.leaf_id = ld.leaf_id
GROUP BY ld.sim_day, l.plant_id;
