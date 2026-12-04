#pragma once

#include "telemetry_receiver.h"

inline const char* linkStatusText(LinkStatus status) {
  switch (status) {
    case LinkStatus::Connected: return "CONNECTED";
    case LinkStatus::DataError: return "DATA ERROR";
    case LinkStatus::NoSignal: return "NO SIGNAL";
    case LinkStatus::Waiting: return "WAITING FOR DATA";
  }
  return "WAITING FOR DATA";
}
