#pragma once
#include "Common/Conf.h"
#include "MaaUtils/NoWarningCV.hpp"
#include <optional>
MAA_CTRL_UNIT_NS_BEGIN
class ScreencapBase {
public:
    virtual ~ScreencapBase() = default;
    virtual std::optional<cv::Mat> screencap() = 0;
    virtual void inactive() {}
};
MAA_CTRL_UNIT_NS_END
