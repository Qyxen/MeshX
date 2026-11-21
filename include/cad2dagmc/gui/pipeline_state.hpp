// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <utility>

namespace cad2dagmc::gui {

// 7-step pipeline state machine (GUI-3.1 / GUI.md §3.4 — plain data, Qt-free).
enum class StepId : std::size_t {
  Import = 0,
  Heal = 1,
  Imprint = 2,
  Materials = 3,
  Facet = 4,
  Verify = 5,
  Export = 6,
};

enum class StepStatus {
  Blocked,
  Ready,
  Running,
  Done,
  Warning,
  Failed,
  Stale,
};

struct StepState {
  StepStatus status = StepStatus::Blocked;
  double seconds = 0.0;
  std::string summary;
  bool is_preview = false;  // True when Facet has only auto-preview facets (I17)
};

struct PipelineState {
  std::array<StepState, 7> steps;

  PipelineState() {
    steps[static_cast<std::size_t>(StepId::Import)].status = StepStatus::Ready;
    steps[static_cast<std::size_t>(StepId::Import)].summary = "Drop or import CAD / mesh";
  }

  StepState& operator[](StepId id) { return steps[static_cast<std::size_t>(id)]; }
  const StepState& operator[](StepId id) const { return steps[static_cast<std::size_t>(id)]; }
};

inline const char* step_status_label(StepStatus st, bool is_preview = false) {
  if (is_preview && (st == StepStatus::Ready || st == StepStatus::Done)) return "Preview";
  switch (st) {
    case StepStatus::Blocked: return "Blocked";
    case StepStatus::Ready:   return "Ready";
    case StepStatus::Running: return "Running";
    case StepStatus::Done:    return "Done";
    case StepStatus::Warning: return "Warning";
    case StepStatus::Failed:  return "Failed";
    case StepStatus::Stale:   return "Stale";
  }
  return "Ready";
}

inline const char* step_status_role(StepStatus st, bool is_preview = false) {
  if (is_preview && (st == StepStatus::Ready || st == StepStatus::Done)) return "info";
  switch (st) {
    case StepStatus::Blocked: return "muted";
    case StepStatus::Ready:   return "info";
    case StepStatus::Running: return "info";
    case StepStatus::Done:    return "pass";
    case StepStatus::Warning: return "warn";
    case StepStatus::Failed:  return "error";
    case StepStatus::Stale:   return "warn";
  }
  return "muted";
}

inline bool can_run(const PipelineState& s, StepId id) {
  for (const auto& st : s.steps) {
    if (st.status == StepStatus::Running) return false;
  }
  if (id == StepId::Import) return true;
  const auto imp = s[StepId::Import].status;
  if (imp != StepStatus::Done && imp != StepStatus::Warning) return false;
  if (id == StepId::Verify || id == StepId::Export) {
    const auto fac = s[StepId::Facet].status;
    return fac == StepStatus::Done || fac == StepStatus::Warning ||
           fac == StepStatus::Stale || s[StepId::Facet].is_preview;
  }
  return true;
}

inline void mark_stale_if_ran(StepState& st) {
  if (st.status == StepStatus::Done || st.status == StepStatus::Warning) {
    st.status = StepStatus::Stale;
  }
}

inline void on_step_started(PipelineState& s, StepId id) {
  s[id].status = StepStatus::Running;
}

inline void on_step_finished(PipelineState& s,
                             StepId id,
                             bool ok,
                             double seconds,
                             std::string summary,
                             bool warning = false,
                             bool is_preview = false) {
  auto& cur = s[id];
  cur.seconds = seconds;
  cur.summary = std::move(summary);
  cur.is_preview = is_preview;
  if (!ok) {
    cur.status = StepStatus::Failed;
    return;
  }
  if (id == StepId::Facet && is_preview) {
    // Preview facet keeps Facet step Ready for final faceting (GUI-3.1 / I17),
    // while unblocking Verify and Export.
    cur.status = StepStatus::Ready;
    if (s[StepId::Verify].status == StepStatus::Blocked) {
      s[StepId::Verify].status = StepStatus::Ready;
    }
    if (s[StepId::Export].status == StepStatus::Blocked) {
      s[StepId::Export].status = StepStatus::Ready;
    }
    return;
  }
  cur.status = warning ? StepStatus::Warning : StepStatus::Done;

  if (id == StepId::Import) {
    for (StepId d : {StepId::Heal, StepId::Imprint, StepId::Materials, StepId::Facet}) {
      s[d].status = StepStatus::Ready;
      s[d].is_preview = false;
    }
    s[StepId::Verify].status = StepStatus::Blocked;
    s[StepId::Export].status = StepStatus::Blocked;
  } else if (id == StepId::Heal) {
    for (StepId d : {StepId::Imprint, StepId::Facet, StepId::Verify, StepId::Export}) {
      mark_stale_if_ran(s[d]);
    }
  } else if (id == StepId::Imprint) {
    // Imprint preserves materials (steps.md 4.2), so it does not stale Materials.
    for (StepId d : {StepId::Facet, StepId::Verify, StepId::Export}) {
      mark_stale_if_ran(s[d]);
    }
  } else if (id == StepId::Materials) {
    for (StepId d : {StepId::Verify, StepId::Export}) {
      mark_stale_if_ran(s[d]);
    }
  } else if (id == StepId::Facet) {
    for (StepId d : {StepId::Verify, StepId::Export}) {
      if (s[d].status == StepStatus::Blocked) s[d].status = StepStatus::Ready;
      else mark_stale_if_ran(s[d]);
    }
  } else if (id == StepId::Verify) {
    if (s[StepId::Export].status == StepStatus::Blocked) {
      s[StepId::Export].status = StepStatus::Ready;
    } else {
      mark_stale_if_ran(s[StepId::Export]);
    }
  }
}

inline void on_settings_changed(PipelineState& s, StepId id) {
  mark_stale_if_ran(s[id]);
  if (id == StepId::Heal) {
    for (StepId d : {StepId::Imprint, StepId::Facet, StepId::Verify, StepId::Export}) {
      mark_stale_if_ran(s[d]);
    }
  } else if (id == StepId::Imprint) {
    for (StepId d : {StepId::Facet, StepId::Verify, StepId::Export}) {
      mark_stale_if_ran(s[d]);
    }
  } else if (id == StepId::Materials || id == StepId::Facet) {
    for (StepId d : {StepId::Verify, StepId::Export}) {
      mark_stale_if_ran(s[d]);
    }
  } else if (id == StepId::Verify) {
    mark_stale_if_ran(s[StepId::Export]);
  }
}

inline void on_geometry_changed(PipelineState& s) {
  for (StepId d : {StepId::Heal, StepId::Imprint, StepId::Materials,
                   StepId::Facet, StepId::Verify, StepId::Export}) {
    mark_stale_if_ran(s[d]);
  }
}

}  // namespace cad2dagmc::gui
