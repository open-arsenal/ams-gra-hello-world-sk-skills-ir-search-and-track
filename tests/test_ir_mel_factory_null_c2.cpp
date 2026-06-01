#include <memory>
#include <string_view>
#include <vector>

#include <irmel/library/irmel-types/ChannelCapability.h>
#include <irmel/library/irmel-types/Control.h>
#include <mel/library/CommonMEL.h>

namespace {
class TestControl final : public ams::iface::irmel::Control {
public:
  ams::iface::irmel::Return init(const std::string & = "") override {
    return ams::iface::irmel::Return::Success;
  }
  const std::vector<ams::iface::irmel::ChannelCapability> &
  getCapabilities() const override {
    static std::vector<ams::iface::irmel::ChannelCapability> caps = {
        ams::iface::irmel::ChannelCapability(
            ams::iface::mel::UCI_ID{}, 0, 0, 8, 0, 0,
            ams::iface::irmel::PixelFormat::Mono, {}, ams::iface::mel::UCI_ID{},
            ams::iface::mel::ComponentLocation{},
            {ams::iface::irmel::ChannelType::IRSTImage,
             ams::iface::irmel::ChannelType::CommandAndControl},
            0, false, false, {}, {}, {})};
    return caps;
  }
  ams::iface::mel::VersionInfo getVersionInfo() const override {
    return ams::iface::mel::VersionInfo(1, 0, "Test", "Test");
  }
  std::shared_ptr<ams::iface::irmel::Channel>
  attachChannel(const ams::iface::irmel::Config &config) override {
    if (config.getChannelType() ==
        ams::iface::irmel::ChannelType::CommandAndControl) {
      return nullptr;
    }
    return nullptr;
  }
  ams::iface::irmel::Return
  detachChannel(std::shared_ptr<ams::iface::irmel::Channel>) override {
    return ams::iface::irmel::Return::Success;
  }
};
} // namespace

extern "C" std::shared_ptr<ams::iface::irmel::Control>
getControl(std::string_view, std::shared_ptr<::API_Manager>) {
  return std::make_shared<TestControl>();
}