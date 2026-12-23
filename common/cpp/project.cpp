#include "project.hpp"

#include <algorithm>

using nlohmann::json;

void Totals::add(const Totals& more) {
  keys += std::max<std::int64_t>(0, more.keys);
  errors += std::max<std::int64_t>(0, more.errors);
  characters += std::max<std::int64_t>(0, more.characters);
  milliseconds += std::max<std::int64_t>(0, more.milliseconds);
}

json Totals::to_json() const {
  return json{{"keys", keys}, {"errors", errors}, {"characters", characters}, {"milliseconds", milliseconds}};
}

Totals Totals::from_json(const json& value) {
  Totals totals;
  if (!value.is_object()) return totals;
  totals.keys = value.value("keys", std::int64_t{0});
  totals.errors = value.value("errors", std::int64_t{0});
  totals.characters = value.value("characters", std::int64_t{0});
  totals.milliseconds = value.value("milliseconds", std::int64_t{0});
  return totals;
}

const char* name_of(Status status) {
  switch (status) {
    case Status::typed: return "typed";
    case Status::skipped: return "skipped";
    default: return "pending";
  }
}

Status status_from(const std::string& name) {
  return name == "typed" ? Status::typed : name == "skipped" ? Status::skipped : Status::pending;
}
