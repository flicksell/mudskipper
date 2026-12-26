#include <zmq.hpp>

int main() {
    zmq::context_t context;
    zmq::socket_t a(context, zmq::socket_type::pair), b(context, zmq::socket_type::pair);
    a.bind("inproc://test");
    b.connect("inproc://test");
    b.send(zmq::str_buffer("hello"), zmq::send_flags::none);
    zmq::message_t message;
    return a.recv(message) && message.to_string() == "hello" ? 0 : 1;
}
