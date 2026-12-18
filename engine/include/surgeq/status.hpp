// Error codes returned by engine operations. The engine never throws.
#ifndef SURGEQ_STATUS_HPP
#define SURGEQ_STATUS_HPP

#include <cstdint>

namespace surgeq {

enum class Status : std::uint8_t {
    Ok = 0,
    Full,             // capacity reached; nothing was overwritten
    Empty,            // nothing to pop / peek
    InvalidSlot,      // slot index outside [0, slotLimit)
    AlreadyPresent,   // slot is already in this structure
    NotPresent,       // slot is not in this structure
    InvalidArgument,  // null storage, zero capacity, bad size, ...
};

inline const char* status_name(Status s) {
    switch (s) {
        case Status::Ok: return "Ok";
        case Status::Full: return "Full";
        case Status::Empty: return "Empty";
        case Status::InvalidSlot: return "InvalidSlot";
        case Status::AlreadyPresent: return "AlreadyPresent";
        case Status::NotPresent: return "NotPresent";
        case Status::InvalidArgument: return "InvalidArgument";
    }
    return "Unknown";
}

}  // namespace surgeq

#endif  // SURGEQ_STATUS_HPP
