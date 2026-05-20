#include <amqp.h>
#include <amqp_tcp_socket.h>
#include <iostream>
#include <string>
#include <cstring>
#include <thread>
#include <chrono>

namespace {

void LogEvent(const std::string& message) {
  auto now = std::time(nullptr);
  auto tm = *std::localtime(&now);
  char time_str[100];
  std::strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", &tm);
  std::cout << "[" << time_str <<"] EVENT: " << message << std::endl;
}

bool ConnectToRabit(amqp_connection_state_t& conn,
                       const std::string& host, int port) {
  conn = amqp_new_connection();
  amqp_socket_t* socket = amqp_tcp_socket_new(conn);
  if (!socket) {
    std::cerr << "Failed to create socket" << std::endl;
    return false;
  }

  int status = amqp_socket_open(socket, host.c_str(), port);
  if (status != AMQP_STATUS_OK) {
    std::cerr << "Failed to open socket: " << status << std::endl;
    amqp_destroy_connection(conn);
    return false;
  }

  amqp_rpc_reply_t reply =
      amqp_login(conn, "/", 0, 131072, 0, AMQP_SASL_METHOD_PLAIN, "guest",
                 "guest");
  if (reply.reply_type != AMQP_RESPONSE_NORMAL) {
    std::cerr << "Failed to login" << std::endl;
    amqp_connection_close(conn, AMQP_REPLY_SUCCESS);
    amqp_destroy_connection(conn);
    return false;
  }

  amqp_channel_open(conn, 1);
  reply = amqp_get_rpc_reply(conn);
  if (reply.reply_type != AMQP_RESPONSE_NORMAL) {
    std::cerr << "Failed to open RabbitMQ channel" << std::endl;
    amqp_connection_close(conn, AMQP_REPLY_SUCCESS);
    amqp_destroy_connection(conn);
    return false;
  }

  std::cout << "Connectedd at " << host << ":" << port << std::endl;
  return true;
}

bool DeclareQueueAndBind(amqp_connection_state_t conn,
                         const std::string& exchange_name,
                         const std::string& queue_name,
                         const std::string& routing_key) {
  amqp_exchange_declare(conn, 1, amqp_cstring_bytes(exchange_name.c_str()),
                        amqp_cstring_bytes("topic"), 0, 0, 0, 0,
                        amqp_empty_table);
  amqp_rpc_reply_t reply = amqp_get_rpc_reply(conn);
  if (reply.reply_type != AMQP_RESPONSE_NORMAL) {
    std::cerr << "Failed: " << exchange_name << std::endl;
    return false;
  }

  amqp_queue_declare(conn, 1, amqp_cstring_bytes(queue_name.c_str()), 0, 1, 0, 0,
                     amqp_empty_table);
  reply = amqp_get_rpc_reply(conn);
  if (reply.reply_type != AMQP_RESPONSE_NORMAL) {
    std::cerr << "Failed: " << queue_name << std::endl;
    return false;
  }

  amqp_queue_bind(conn, 1, amqp_cstring_bytes(queue_name.c_str()),
                  amqp_cstring_bytes(exchange_name.c_str()),
                  amqp_cstring_bytes(routing_key.c_str()), amqp_empty_table);
  reply = amqp_get_rpc_reply(conn);
  if (reply.reply_type != AMQP_RESPONSE_NORMAL) {
    std::cerr << "Failed" << std::endl;
    return false;
  }
  return true;
}

}  // namespace

int main() {
  std::string rabbitmq_host = "rabbitmq";
  int rabbitmq_port = 5672;

  const char* host_env = std::getenv("RABBITMQ_HOST");
  if (host_env) rabbitmq_host = host_env;

  const char* port_env = std::getenv("RABBITMQ_PORT");
  if (port_env) rabbitmq_port = std::stoi(port_env);

  amqp_connection_state_t conn = nullptr;

  int retry_count = 0;
  while (!ConnectToRabit(conn, rabbitmq_host, rabbitmq_port)) {
    retry_count++;
    if (retry_count >= 10) {
      std::cerr << "Failed to connect to rabit" << std::endl;
      return 1;
    }
    std::this_thread::sleep_for(std::chrono::seconds(2));
  }

  std::string exchange_name = "jwt_auth.events";
  std::string goal_queue = "goal_events";
  std::string task_queue = "task_events";

  if (!DeclareQueueAndBind(conn, exchange_name, goal_queue, "GoalCreated")) {
    std::cerr << "Failed to setup goal queue" << std::endl;
    amqp_connection_close(conn, AMQP_REPLY_SUCCESS);
    amqp_destroy_connection(conn);
    return 1;
  }

  if (!DeclareQueueAndBind(conn, exchange_name, task_queue, "TaskStatusUpdated")) {
    std::cerr << "Failed to setup task queue" << std::endl;
    amqp_connection_close(conn, AMQP_REPLY_SUCCESS);
    amqp_destroy_connection(conn);
    return 1;
  }

  amqp_basic_qos(conn, 1, 0, 1, 0);
  amqp_rpc_reply_t reply = amqp_get_rpc_reply(conn);
  if (reply.reply_type != AMQP_RESPONSE_NORMAL) {
    std::cerr << "Failed to set QoS" << std::endl;
  }

  amqp_basic_consume(conn, 1, amqp_cstring_bytes(goal_queue.c_str()), 
                     amqp_cstring_bytes(goal_queue.c_str()), 0, 0, 0, amqp_empty_table);
  reply = amqp_get_rpc_reply(conn);
  if (reply.reply_type != AMQP_RESPONSE_NORMAL) {
    std::cerr << "Failed to start consuming" << std::endl;
  }

  amqp_basic_consume(conn, 1, amqp_cstring_bytes(task_queue.c_str()),
                     amqp_cstring_bytes(task_queue.c_str()), 0, 0, 0, amqp_empty_table);
  reply = amqp_get_rpc_reply(conn);
  if (reply.reply_type != AMQP_RESPONSE_NORMAL) {
    std::cerr << "Failed to start consuming" << std::endl;
  }

  LogEvent("Consumer started, listening for events...");

  while (true) {
    amqp_envelope_t envelope;
    amqp_maybe_release_buffers(conn);

    amqp_rpc_reply_t res = amqp_consume_message(conn, &envelope, nullptr, 0);
    if (res.reply_type != AMQP_RESPONSE_NORMAL) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      continue;
    }

    const std::string body(
        static_cast<char*>(envelope.message.body.bytes),
        envelope.message.body.len);

    const std::string queue_name(
        static_cast<char*>(envelope.consumer_tag.bytes),
        envelope.consumer_tag.len);

    LogEvent("Received from queue [" + queue_name + "]: " + body);

    amqp_basic_ack(conn, 1, envelope.delivery_tag, 0);
    amqp_destroy_envelope(&envelope);
  }

  amqp_channel_close(conn, 1, AMQP_REPLY_SUCCESS);
  amqp_connection_close(conn, AMQP_REPLY_SUCCESS);
  amqp_destroy_connection(conn);
  return 0;
}