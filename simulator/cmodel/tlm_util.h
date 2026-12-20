#pragma once

#include <cstdint>
#include <cstring>

#include <systemc.h>
#include <tlm.h>

#include "functional/system_bus.h"

namespace loongrisc {

// 全局时钟周期：1 ns。所有 cmodel 模块共享该时间基准。
inline sc_core::sc_time cyclePeriod() {
  return sc_core::sc_time(1, sc_core::SC_NS);
}

inline sc_core::sc_time cyclesToTime(std::uint32_t cycles) {
  return cyclePeriod() * static_cast<double>(cycles);
}

// TLM-2.0 扩展：在 Host 事务中携带取指标记和功能总线状态。
struct BusExtension : tlm::tlm_extension<BusExtension> {
  bool isFetch = false;
  BusStatus status = BusStatus::Ok;

  tlm::tlm_extension_base* clone() const override {
    return new BusExtension(*this);
  }
  void copy_from(const tlm::tlm_extension_base& ext) override {
    *this = static_cast<const BusExtension&>(ext);
  }
};

inline void setReadResponse(tlm::tlm_generic_payload& trans, BusStatus status) {
  trans.set_response_status(status == BusStatus::Ok ? tlm::TLM_OK_RESPONSE
                            : status == BusStatus::Unmapped
                                ? tlm::TLM_ADDRESS_ERROR_RESPONSE
                                : tlm::TLM_GENERIC_ERROR_RESPONSE);
  trans.set_dmi_allowed(false);
}

inline std::uint32_t readPayload(const tlm::tlm_generic_payload& trans) {
  std::uint32_t value = 0;
  const std::uint32_t length = trans.get_data_length();
  if (length <= sizeof(value) && trans.get_data_ptr() != nullptr) {
    std::memcpy(&value, trans.get_data_ptr(), length);
  }
  return value;
}

inline void writePayload(tlm::tlm_generic_payload& trans, std::uint32_t value) {
  const std::uint32_t length = trans.get_data_length();
  if (length <= sizeof(value) && trans.get_data_ptr() != nullptr) {
    std::memcpy(trans.get_data_ptr(), &value, length);
  }
}

} // namespace loongrisc
