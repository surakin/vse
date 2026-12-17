#include "navigation/status.h"

namespace vse::nav
{

const char* StatusName(Status status)
{
    switch (status)
    {
    case Status::Ok: return "Ok";
    case Status::InvalidParam: return "InvalidParam";
    case Status::OutOfNodes: return "OutOfNodes";
    case Status::PartialPath: return "PartialPath";
    case Status::Stale: return "Stale";
    case Status::Corrupt: return "Corrupt";
    case Status::Unsupported: return "Unsupported";
    case Status::NotFound: return "NotFound";
    case Status::Budget: return "Budget";
    case Status::InProgress: return "InProgress";
    }
    return "Unknown";
}

}  // namespace vse::nav
