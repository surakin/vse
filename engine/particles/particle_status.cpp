#include "particles/particle_status.h"

namespace vse::particles
{

const char* StatusName(Status status)
{
    switch (status)
    {
    case Status::Ok: return "Ok";
    case Status::InvalidParam: return "InvalidParam";
    case Status::Stale: return "Stale";
    case Status::Corrupt: return "Corrupt";
    case Status::Unsupported: return "Unsupported";
    case Status::NotFound: return "NotFound";
    case Status::Budget: return "Budget";
    }
    return "Unknown";
}

}  // namespace vse::particles
