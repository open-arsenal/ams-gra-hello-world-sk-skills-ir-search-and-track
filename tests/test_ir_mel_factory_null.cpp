#include <memory>
#include <string_view>

#include <irmel/library/irmel-types/Control.h>
#include <mel/library/CommonMEL.h>

extern "C" std::shared_ptr<ams::iface::irmel::Control>
getControl(std::string_view, std::shared_ptr<::API_Manager>) {
  return nullptr;
}
