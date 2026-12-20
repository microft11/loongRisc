#include "cmodel/sram_module.h"

namespace loongrisc {

SramModule::SramModule(sc_core::sc_module_name name)
    : sc_core::sc_module(name) {}

void SramModule::rebind(DeviceSram& sram) {
  sram_ = &sram;
}

void SramModule::reset() {
  owner_ = Owner::None;
  pendingOwner_ = Owner::None;
  turnaround_ = 0;
}

SramModule::Owner SramModule::grant(Owner owner) {
  if (stats_ != nullptr && owner != Owner::None) {
    stats_->sramPortCycles++;
    switch (owner) {
    case Owner::Matrix:
      stats_->sramMatrixCycles++;
      break;
    case Owner::Vector:
      stats_->sramVectorCycles++;
      break;
    case Owner::Scalar:
      stats_->sramScalarCycles++;
      break;
    case Owner::Dma:
      stats_->sramDmaCycles++;
      break;
    case Owner::None:
      break;
    }
  }
  return owner;
}

SramModule::Owner SramModule::arbitrate(bool matrixBusy, bool vectorBusy,
                                        bool scalarBusy, bool dmaRequest) {
  // 端口切换的访问延迟（turnaround）期间不授予任何使用者。
  if (turnaround_ > 0U) {
    --turnaround_;
    if (turnaround_ == 0U) {
      owner_ = pendingOwner_;
      pendingOwner_ = Owner::None;
      return grant(owner_);
    }
    return Owner::None;
  }

  Owner desired = Owner::None;
  if (matrixBusy) {
    desired = Owner::Matrix;
  } else if (vectorBusy) {
    desired = Owner::Vector;
  } else if (scalarBusy) {
    desired = Owner::Scalar;
  } else if (dmaRequest) {
    desired = Owner::Dma;
  }

  // 端口在背靠背切换使用者时，先经过 sramAccessLatencyCycles 的空闲周期。
  if (desired != Owner::None && owner_ != Owner::None && desired != owner_ &&
      config_.sramAccessLatencyCycles > 0U) {
    turnaround_ = config_.sramAccessLatencyCycles;
    pendingOwner_ = desired;
    return Owner::None;
  }

  owner_ = desired;
  return grant(owner_);
}

} // namespace loongrisc
