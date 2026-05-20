#include <events/event_publisher.hpp>

#include <amqp.h>
#include <amqp_tcp_socket.h>
#include <sstream>
#include <iostream>
#include <iomanip>
#include <cstring>
#include <ctime>
#include <uuid/uuid.h>
#include <userver/logging/log.hpp>

namespace jwt_auth::events {

namespace {

std::string GetCurrentTimestamp() {
  auto now = std::time(nullptr);
  auto tm = *std::localtime(&now);
  std::ostringstream oss;
  oss << std::put_time(&tm, "%Y-%m-%dT%H:%M:%SZ");
  return oss.str();
}

std::string GenerateEventId() {
  uuid_t uuid;
  uuid_generate(uuid);
  char uuid_str[37];
  uuid_unparse(uuid, uuid_str);
  return std::string(uuid_str);
}

}  // namespace

struct EventPublisher::Impl {
  amqp_connection_state_t conn{nullptr};
  std::string rabbitmq_host = "rabbitmq";
  int rabbitmq_port = 5672;
  std::string exchange_name = "jwt_auth.events";

  Impl() {
    const char* host_env = std::getenv("RABBITMQ_HOST");
    if (host_env) rabbitmq_host = host_env;

    const char* port_env = std::getenv("RABBITMQ_PORT");
    if (port_env) rabbitmq_port = std::stoi(port_env);
  }

  void Connect() {
    if (conn) return;

    conn = amqp_new_connection();
    amqp_socket_t* socket = amqp_tcp_socket_new(conn);
    if (!socket) {
      LOG_WARNING() << "Failed to create RabbitMQ";
      return;
    }

    int status = amqp_socket_open(socket, rabbitmq_host.c_str(), rabbitmq_port);
    if (status != AMQP_STATUS_OK) {
      LOG_WARNING() << "Failed to open socket: " << status;
      amqp_connection_close(conn, AMQP_REPLY_SUCCESS);
      amqp_destroy_connection(conn);
      conn = nullptr;
      return;
    }

    amqp_rpc_reply_t reply =
        amqp_login(conn, "/", 0, 131072, 0, AMQP_SASL_METHOD_PLAIN, "guest",
                   "guest");
    if (reply.reply_type != AMQP_RESPONSE_NORMAL) {
      LOG_WARNING() << "Failed to login";
      amqp_connection_close(conn, AMQP_REPLY_SUCCESS);
      amqp_destroy_connection(conn);
      conn = nullptr;
      return;
    }

    amqp_channel_open(conn, 1);
    reply = amqp_get_rpc_reply(conn);
    if (reply.reply_type != AMQP_RESPONSE_NORMAL) {
      LOG_WARNING() << "Failed to open channel";
      amqp_connection_close(conn, AMQP_REPLY_SUCCESS);
      amqp_destroy_connection(conn);
      conn = nullptr;
      return;
    }

    amqp_exchange_declare(conn, 1, amqp_cstring_bytes(exchange_name.c_str()),
                          amqp_cstring_bytes("topic"), 0, 0, 0, 0,
                          amqp_empty_table);
    reply = amqp_get_rpc_reply(conn);
    if (reply.reply_type != AMQP_RESPONSE_NORMAL) {
      LOG_WARNING() << "Failed to declare exchange";
    }

    DeclareQueue("goal_events", "GoalCreated");
    DeclareQueue("task_events", "TaskStatusUpdated");

    LOG_INFO() << "Connected at " << rabbitmq_host << ":"
               << rabbitmq_port;
  }

  void DeclareQueue(const std::string& queue_name,
                    const std::string& routing_key) {
    amqp_rpc_reply_t reply;

    amqp_queue_declare(conn, 1, amqp_cstring_bytes(queue_name.c_str()), 0, 1,
                       0, 0, amqp_empty_table);
    reply = amqp_get_rpc_reply(conn);
    if (reply.reply_type != AMQP_RESPONSE_NORMAL) {
      LOG_WARNING() << "Failed to declare queue   " << queue_name;
      return;
    }

    amqp_queue_bind(conn, 1, amqp_cstring_bytes(queue_name.c_str()),
                    amqp_cstring_bytes(exchange_name.c_str()),
                    amqp_cstring_bytes(routing_key.c_str()), amqp_empty_table);
    reply = amqp_get_rpc_reply(conn);
    if (reply.reply_type != AMQP_RESPONSE_NORMAL) {
      LOG_WARNING() << "Failed to bind queue " << queue_name << " to "
                    << exchange_name << " with key " << routing_key;
    }
  }

  void Disconnect() {
    if (!conn) return;
    amqp_channel_close(conn, 1, AMQP_REPLY_SUCCESS);
    amqp_connection_close(conn, AMQP_REPLY_SUCCESS);
    amqp_destroy_connection(conn);
    conn = nullptr;
  }

  void PublishEvent(const std::string& event_type,
                   const std::string& json_payload) {
    if (!conn) Connect();
    if (!conn) {
      LOG_WARNING() << "Cannot publish event";
      return;
    }

    amqp_basic_properties_t props;
    memset(&props, 0, sizeof(amqp_basic_properties_t));
    props._flags = AMQP_BASIC_CONTENT_TYPE_FLAG | AMQP_BASIC_DELIVERY_MODE_FLAG;
    props.content_type = amqp_cstring_bytes("application/json");
    props.delivery_mode = 2;

    int status = amqp_basic_publish(
        conn, 1, amqp_cstring_bytes(exchange_name.c_str()),
        amqp_cstring_bytes(event_type.c_str()), 0, 0, &props,
        amqp_cstring_bytes(json_payload.c_str()));

    if (status != AMQP_STATUS_OK) {
      LOG_WARNING() << "Failed to publish event: " << status;
    } else {
      LOG_DEBUG() << "Published event: " << event_type;
    }
  }
};

EventPublisher::EventPublisher() : impl_(std::make_unique<Impl>()) {
  try {
    impl_->Connect();
  } catch (const std::exception& e) {
    LOG_WARNING() << "Failed: " << e.what();
  }
}

EventPublisher::~EventPublisher() {
  if (impl_) {
    impl_->Disconnect();
  }
}

void EventPublisher::PublishMessage(const std::string& event_type,
                                   const std::string& json_payload) {
  if (!impl_) return;
  impl_->PublishEvent(event_type, json_payload);
}

void EventPublisher::PublishGoalCreated(const GoalCreatedEvent& event) {
  std::ostringstream json;
  json << "{"
       << "\"eventType\":\"GoalCreated\","
       << "\"eventId\":\"" << GenerateEventId() << "\","
       << "\"timestamp\":\"" << GetCurrentTimestamp() << "\","
       << "\"source\":\"jwt_auth_service\","
       << "\"payload\":{"
       << "\"goal_id\":\"" << event.goal_id << "\","
       << "\"user_id\":" << event.user_id << ","
       << "\"title\":\"" << event.title << "\","
       << "\"description\":\"" << event.description << "\""
       << "}"
       << "}";
  PublishMessage("GoalCreated", json.str());
}

void EventPublisher::PublishTaskStatusUpdated(
    const TaskStatusUpdatedEvent& event) {
  std::ostringstream json;
  json << "{"
       << "\"eventType\":\"TaskStatusUpdated\","
       << "\"eventId\":\"" << GenerateEventId() << "\","
       << "\"timestamp\":\"" << GetCurrentTimestamp() << "\","
       << "\"source\":\"jwt_auth_service\","
       << "\"payload\":{"
       << "\"task_id\":" << event.task_id << ","
       << "\"goal_id\":" << event.goal_id << ","
       << "\"user_id\":" << event.user_id << ","
       << "\"old_status\":\"" << event.old_status << "\","
       << "\"new_status\":\"" << event.new_status << "\""
       << "}"
       << "}";
  PublishMessage("TaskStatusUpdated", json.str());
}

}  // namespace jwt_auth::events
