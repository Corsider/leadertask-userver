#pragma once

#include <string>
#include <cstdint>
#include <chrono>

namespace jwt_auth::events {

struct GoalCreatedEvent {
  std::string goal_id;
  std::int64_t user_id;
  std::string title;
  std::string description;
};

struct TaskStatusUpdatedEvent {
  std::int64_t task_id;
  std::int64_t goal_id;
  std::int64_t user_id;
  std::string old_status;
  std::string new_status;
};

}  // namespace jwt_auth::events
