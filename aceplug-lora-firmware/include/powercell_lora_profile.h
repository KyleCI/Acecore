#pragma once

// Both collector and sockets must run the same profile. SF9 improves receive
// sensitivity at the cost of airtime; retain BW125k and CR4/5.
namespace PowercellLoRa {
constexpr int spreadingFactor = 9;
constexpr long bandwidth = 125000;
constexpr int codingRate = 5;
constexpr long preambleLength = 12;
// Allow an addressed command to finish before periodic telemetry takes TX.
constexpr unsigned long receiveGuardMs = 600;
}
