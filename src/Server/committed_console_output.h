#pragma once
#include <cstdint>
#include <string>

// Called on the server thread. Administrative output is released only after
// its associated storage generation commits; no database wait runs in Tick.
bool QueueCommittedConsoleOutput(std::string message, std::uint64_t save_generation);
void PublishCommittedConsoleOutput();
