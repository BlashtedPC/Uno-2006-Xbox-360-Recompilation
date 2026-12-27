#pragma once
#include "uno_wii_pointer.h"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <locale>
#include <string_view>

namespace uno::wii {
inline constexpr float kCalibrationInset=.1f;
inline constexpr std::string_view kCalibrationName="uno-wii-pointer-v1.txt";
inline std::optional<Calibration> NormalizeCorners(Point top_left,Point bottom_right) {
    const auto extent=[](float upper,float lower) {
        const float span=(lower-upper)/(1-2*kCalibrationInset);
        return std::array<float,2>{upper-kCalibrationInset*span,upper+(1-kCalibrationInset)*span};
    };
    if (!(top_left.x>bottom_right.x+70 && top_left.y+70<bottom_right.y) ||
        top_left.x>1023 || bottom_right.x<0 || top_left.y<0 || bottom_right.y>767) return {};
    const auto x=extent(top_left.x,bottom_right.x), y=extent(top_left.y,bottom_right.y);
    Calibration c{{x[0],y[0]},{x[1],y[1]}};
    if(!c.valid()) return {};
    return c;
}
inline bool AcceptSavedCalibration(const Calibration& c) {
    return c.valid() && c.top_left.x>c.bottom_right.x && c.top_left.y<c.bottom_right.y &&
           c.top_left.x<1400 && c.bottom_right.x>-400 && c.top_left.y>-400 &&
           c.bottom_right.y<1200;
}
inline std::optional<Calibration> LoadCalibration(const std::filesystem::path& path) {
    std::error_code ec;
    if (std::filesystem::file_size(path,ec)>200 || ec) return {};
    std::ifstream file(path);
    file.imbue(std::locale::classic());
    Calibration c; std::string magic; char extra;
    if (!(file>>magic>>c.top_left.x>>c.top_left.y>>c.bottom_right.x>>c.bottom_right.y) ||
        magic!="UNO_WII_CALIBRATION_V1" || (file>>extra) || !AcceptSavedCalibration(c)) return {};
    return c;
}
inline bool StoreCalibration(const std::filesystem::path& path,const Calibration& c) {
    if (!AcceptSavedCalibration(c) || !path.is_absolute()) return false;
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(),ec);
    if (ec) return false;
    auto temporary=path; temporary+=".tmp";
    std::ofstream file(temporary,std::ios::out|std::ios::trunc);
    file.imbue(std::locale::classic());
    file<<std::setprecision(9)<<"UNO_WII_CALIBRATION_V1\n"<<c.top_left.x<<' '<<c.top_left.y
        <<' '<<c.bottom_right.x<<' '<<c.bottom_right.y<<'\n';
    file.close();
    if (!file) return false;
    std::filesystem::rename(temporary,path,ec);
    if(ec) {
        std::error_code ignored;
        std::filesystem::remove(temporary,ignored);
    }
    return !ec;
}
enum class CalibrationStage { kTopLeft, kBottomRight, kDone };
struct CalibrationAdvance {
    std::optional<Calibration> completed;
    bool rejected{};
};
class TwoPointSetup {
  public:
    CalibrationStage stage() const { return stage_; }
    bool has_aim() const { return aim_.has_value(); }
    CalibrationAdvance Feed(std::optional<Frame> f) {
        if(!f) {
            // Tracking loss doesn't provide a button release; reconnecting
            // while A is down cannot accept a point.
            previous_a_=true;
            aim_.reset();
            return {};
        }
        aim_=Aim(*f,aim_?std::optional(aim_->position):std::nullopt);
        const bool pressed=f->a&&!previous_a_;
        previous_a_=f->a;
        if(!pressed || !aim_) return {};
        if(stage_==CalibrationStage::kTopLeft) {
            first_=aim_->position;
            stage_=CalibrationStage::kBottomRight;
        } else if(stage_==CalibrationStage::kBottomRight) {
            const auto c=NormalizeCorners(first_, aim_->position);
            if (!c) {
                stage_=CalibrationStage::kTopLeft;
                return {{},true};
            }
            stage_=CalibrationStage::kDone;
            return {c,false};
        }
        return {};
    }
  private:
    CalibrationStage stage_{CalibrationStage::kTopLeft};
    std::optional<Pointer> aim_;
    Point first_{};
    bool previous_a_{true};
};
}
