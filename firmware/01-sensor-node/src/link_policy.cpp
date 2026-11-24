#include "link_policy.h"

namespace link_policy {

ResolvePlan planResolve(bool hasCached, bool hasMdns, bool hasFallback, uint32_t failCount) {
  if (hasCached) return {BrokerSource::Cached, BrokerSource::None};
  bool mdnsTurn = hasMdns && (!hasFallback || failCount % 2 == 0);
  if (mdnsTurn) return {BrokerSource::Mdns, hasFallback ? BrokerSource::Fallback : BrokerSource::None};
  if (hasFallback) return {BrokerSource::Fallback, BrokerSource::None};
  return {BrokerSource::None, BrokerSource::None};
}

}  // namespace link_policy
