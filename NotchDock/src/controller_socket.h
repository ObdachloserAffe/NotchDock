#pragma once

#include "controller_input.h"
#include "transfer_tls.h"
#include <functional>

namespace controller_socket {
bool accept(transfer_tls::Stream& stream, std::string_view key);
void run(transfer_tls::Stream& stream, std::stop_token stop, transfer_tls::Clock::time_point expires,
         const std::function<bool(bool, controller_input::Client)>& connected);
}
