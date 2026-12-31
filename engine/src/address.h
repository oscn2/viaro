// Addresses the way people write them, above all in Latin America: "Cra. 7 # 71-21", "Corrientes y Callao", "Calle 60 #491 x 57 y 59",
// "R. Augusta, 1.578 - Consolação", "200 m al norte de la iglesia", coordinates, plus codes. What the map does not have is estimated.
#pragma once
#include "roads.h"
#include "search.h"
namespace viaro {
// Only answers it is fairly sure about; Hit::about when the position is an estimate.
std::vector<Hit> findAddress(Search const& search, Roads const& roads, Roads const& paths, std::string_view query, Pt near);
}  // namespace viaro
