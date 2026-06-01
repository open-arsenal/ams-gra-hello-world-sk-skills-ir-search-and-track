#include <future>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <irmel/library/c2/C2Channel.h>
#include <irmel/library/factory/IRCreateFunctions.h>
#include <irmel/library/image/ImageChannel.h>
#include <irmel/library/irmel-types/ChannelType.h>
#include <irmel/library/irmel-types/Config.h>

namespace {

template <typename T> ams::iface::mel::RequestFor<T> unsupported_request() {
  throw std::logic_error(
      "test MEL channel method was not expected to be called");
}

template <typename T>
ams::iface::mel::RequestFor<T> ready_data(std::shared_ptr<T> data) {
  std::promise<ams::iface::mel::ErrorOr<std::shared_ptr<T>>> promise;
  promise.set_value(
      ams::iface::mel::ErrorOr<std::shared_ptr<T>>(std::move(data)));
  return promise.get_future();
}

template <typename T>
ams::iface::mel::RequestFor<T> ready_error(std::string description) {
  std::promise<ams::iface::mel::ErrorOr<std::shared_ptr<T>>> promise;
  promise.set_value(
      ams::iface::mel::ErrorOr<std::shared_ptr<T>>(ams::iface::mel::Error(
          ams::iface::mel::ErrorCode::InvalidState, std::move(description))));
  return promise.get_future();
}

template <typename T> ams::iface::mel::RequestFor<T> pending_response() {
  static std::vector<std::shared_ptr<
      std::promise<ams::iface::mel::ErrorOr<std::shared_ptr<T>>>>>
      promises;
  auto promise = std::make_shared<
      std::promise<ams::iface::mel::ErrorOr<std::shared_ptr<T>>>>();
  promises.push_back(promise);
  return promise->get_future();
}

class TestImageChannel final : public ams::iface::irmel::ImageChannel {
public:
  ams::iface::mel::RequestFor<ams::iface::irmel::Return>
  sendKeepAliveRep() override {
    return unsupported_request<ams::iface::irmel::Return>();
  }

  ams::iface::mel::RequestFor<ams::iface::irmel::ChannelCommsTestRep>
  send(ams::iface::irmel::ChannelCommsTestReq) override {
    return unsupported_request<ams::iface::irmel::ChannelCommsTestRep>();
  }

  ams::iface::irmel::Return
  registerBuffer(std::shared_ptr<ams::iface::irmel::Buffer>) override {
    return ams::iface::irmel::Return::Success;
  }

  ams::iface::irmel::Return
  unregisterBuffer(std::shared_ptr<ams::iface::irmel::Buffer>) override {
    return ams::iface::irmel::Return::Success;
  }

  ams::iface::irmel::Return enable() override {
    return ams::iface::irmel::Return::Success;
  }

  ams::iface::irmel::Return disable() override {
    return ams::iface::irmel::Return::Success;
  }

  ams::iface::irmel::ChannelCapability getCapabilities() const override {
    ams::iface::irmel::ChannelCapability cap;
    cap.setFormat(ams::iface::irmel::PixelFormat::Mono);
    cap.setBitDepth(8);
    return cap;
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(ams::iface::irmel::Channel &,
                         const ams::iface::irmel::ChannelCommsTestRep *const)>)
      override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::mel::RequestFor<ams::iface::irmel::CameraCommandResp>
  send(ams::iface::irmel::CameraCommand) override {
    return unsupported_request<ams::iface::irmel::CameraCommandResp>();
  }

  ams::iface::mel::RequestFor<ams::iface::irmel::NavigationReportResp>
  send(ams::iface::mel::NavigationReport) override {
    return unsupported_request<ams::iface::irmel::NavigationReportResp>();
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(ams::iface::irmel::Channel &,
                         const ams::iface::irmel::BadPixelList *const)>)
      override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(ams::iface::irmel::Channel &,
                         const ams::iface::irmel::OpticalDistortionMap *const)>)
      override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(ams::iface::irmel::Channel &,
                         const ams::iface::irmel::LineOfSightReport *const)>)
      override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(
          ams::iface::irmel::Channel &,
          const ams::iface::irmel::LineOfSightQuaternion *const)>) override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(ams::iface::irmel::Channel &,
                         const ams::iface::irmel::LineOfSightEuler *const)>)
      override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(ams::iface::irmel::Channel &,
                         const ams::iface::irmel::CameraCommandResp *const)>)
      override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(ams::iface::irmel::Channel &,
                         const ams::iface::irmel::NavigationReportResp *const)>)
      override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<
          void(ams::iface::irmel::Channel &,
               const ams::iface::irmel::LOS3D_KinematicsType *const)> const &)
      override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(
          ams::iface::irmel::Channel &,
          const ams::iface::irmel::CandidateObjectMessage *const)>) override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<
          void(ams::iface::irmel::Channel &,
               const ams::iface::irmel::CandidateObjectPreProcMessage *const)>)
      override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(ams::iface::irmel::Channel &,
                         const ams::iface::irmel::NUC_TempData *const)>)
      override {
    return ams::iface::irmel::Return::NotSupported;
  }
};

class TestC2Channel final : public ams::iface::irmel::C2Channel {
public:
  ams::iface::mel::RequestFor<ams::iface::irmel::Return>
  sendKeepAliveRep() override {
    return unsupported_request<ams::iface::irmel::Return>();
  }

  ams::iface::mel::RequestFor<ams::iface::irmel::ChannelCommsTestRep>
  send(ams::iface::irmel::ChannelCommsTestReq) override {
    return unsupported_request<ams::iface::irmel::ChannelCommsTestRep>();
  }

  ams::iface::irmel::Return
  registerBuffer(std::shared_ptr<ams::iface::irmel::Buffer>) override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::Return
  unregisterBuffer(std::shared_ptr<ams::iface::irmel::Buffer>) override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::Return enable() override {
    return ams::iface::irmel::Return::Success;
  }

  ams::iface::irmel::Return disable() override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::ChannelCapability getCapabilities() const override {
    ams::iface::irmel::ChannelCapability cap;
    cap.setFormat(ams::iface::irmel::PixelFormat::Mono);
    cap.setBitDepth(8);
    return cap;
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(ams::iface::irmel::Channel &,
                         const ams::iface::irmel::ChannelCommsTestRep *const)>)
      override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::mel::RequestFor<ams::iface::irmel::Return>
  send(ams::iface::irmel::BIT_Command) override {
    return unsupported_request<ams::iface::irmel::Return>();
  }

  ams::iface::mel::RequestFor<ams::iface::mel::CalibrationConfiguration>
  send(ams::iface::irmel::CalibrationConfigurationCmd) override {
    return unsupported_request<ams::iface::mel::CalibrationConfiguration>();
  }

  ams::iface::mel::RequestFor<ams::iface::mel::CalibrationStatus>
  send(ams::iface::irmel::CalibrationStatusCmd) override {
    return unsupported_request<ams::iface::mel::CalibrationStatus>();
  }

  ams::iface::mel::RequestFor<ams::iface::irmel::CameraCommandResp>
  send(ams::iface::irmel::CameraCommand) override {
    return unsupported_request<ams::iface::irmel::CameraCommandResp>();
  }

  ams::iface::mel::RequestFor<ams::iface::irmel::CameraProtectCmdResp>
  send(ams::iface::irmel::CameraProtectCmd) override {
    return unsupported_request<ams::iface::irmel::CameraProtectCmdResp>();
  }

  ams::iface::mel::RequestFor<ams::iface::irmel::EraseCommandType>
  send(ams::iface::irmel::EraseCommand) override {
    return unsupported_request<ams::iface::irmel::EraseCommandType>();
  }

  ams::iface::mel::RequestFor<ams::iface::irmel::CommandStatus>
  send(ams::iface::irmel::SystemTrackDataResponse) override {
    return unsupported_request<ams::iface::irmel::CommandStatus>();
  }

  ams::iface::mel::RequestFor<ams::iface::irmel::MFA_Mode>
  send(ams::iface::irmel::ModeCmd) override {
#if defined(TEST_IR_MEL_OPERATE_REJECT)
    return ready_error<ams::iface::irmel::MFA_Mode>(
        "test provider rejected operate command");
#elif defined(TEST_IR_MEL_OPERATE_NULL)
    return ready_data<ams::iface::irmel::MFA_Mode>(nullptr);
#elif defined(TEST_IR_MEL_OPERATE_TIMEOUT)
    return pending_response<ams::iface::irmel::MFA_Mode>();
#else
#error "one TEST_IR_MEL_OPERATE_* mode must be defined"
#endif
  }

  ams::iface::mel::RequestFor<ams::iface::irmel::Return>
  send(ams::iface::irmel::ConfigSetCommand) override {
    return unsupported_request<ams::iface::irmel::Return>();
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(ams::iface::irmel::Channel &,
                         const ams::iface::mel::BIT_Configuration *const)>)
      override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(ams::iface::irmel::Channel &,
                         const ams::iface::irmel::CommandStatus *const)>)
      override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(
          ams::iface::irmel::Channel &,
          const ams::iface::mel::CalibrationConfiguration *const)>) override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(ams::iface::irmel::Channel &,
                         const ams::iface::irmel::CameraProtectCmdResp *const)>)
      override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(ams::iface::irmel::Channel &,
                         const ams::iface::mel::CalibrationStatus *const)>)
      override {
    return ams::iface::irmel::Return::NotSupported;
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(ams::iface::irmel::Channel &,
                         const ams::iface::mel::BIT_Status *const)>) override {
    return ams::iface::irmel::Return::NotSupported;
  }
};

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
      return std::make_shared<TestC2Channel>();
    }
    if (config.getChannelType() == ams::iface::irmel::ChannelType::IRSTImage) {
      return std::make_shared<TestImageChannel>();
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
