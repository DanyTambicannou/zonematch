// ZoneMatch - colour matching of reference zones between shots (OpenFX plugin)
// Copyright (C) 2026 Dany Tambicannou
// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GPL-3.0 section 7(b): see ADDITIONAL_TERMS.md
// ("Based on ZoneMatch by Dany Tambicannou").
//
// P0 skeleton. Three things to check in DaVinci Resolve Studio:
//   1. the plugin loads and renders (pass-through with a test gain);
//   2. a zone can be drawn and dragged in the viewer (overlay interact);
//   3. the "Analyse" button can read the source image outside of a render
//      (fetchImage from instanceChanged). The result goes to the Report field,
//      to a message and to %LOCALAPPDATA%\ZoneMatch\zonematch.log.

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#ifdef __APPLE__
#include <OpenGL/gl.h>
#else
#include <GL/gl.h>
#endif

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>

#include "ofxsImageEffect.h"
#include "ofxsInteract.h"
#include "ofxsProcessing.h"

namespace {

const char* const kPluginId = "fr.danytambicannou.ZoneMatch";
const unsigned int kVersionMajor = 0;
const unsigned int kVersionMinor = 1;
const char* const kAttribution = "Based on ZoneMatch by Dany Tambicannou";

const char* const kParamGain = "testGain";
const char* const kParamZoneCenter = "zone1Center";
const char* const kParamZoneSize = "zone1Size";
const char* const kParamAnalyse = "analyse";
const char* const kParamReport = "report";

// ---------------------------------------------------------------------------
// Diagnostic log (P0): %LOCALAPPDATA%\ZoneMatch\zonematch.log

void logLine(const std::string& message) {
  const char* base = std::getenv("LOCALAPPDATA");
  if (base == nullptr) return;
  std::error_code ec;
  const std::filesystem::path dir = std::filesystem::path(base) / "ZoneMatch";
  std::filesystem::create_directories(dir, ec);
  FILE* f = std::fopen((dir / "zonematch.log").string().c_str(), "a");
  if (f == nullptr) return;
  const std::time_t now = std::time(nullptr);
  char stamp[32] = {0};
  std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", std::localtime(&now));
  std::fprintf(f, "%s %s\n", stamp, message.c_str());
  std::fclose(f);
}

std::string format(const char* fmt, ...) {
  char buffer[1024];
  va_list args;
  va_start(args, fmt);
  std::vsnprintf(buffer, sizeof buffer, fmt, args);
  va_end(args);
  return buffer;
}

// ---------------------------------------------------------------------------
// Zone geometry, in canonical coordinates. The zone is a square whose side is
// a fraction of the source width.

struct ZoneRect {
  double x1, y1, x2, y2;
  bool contains(double x, double y) const { return x >= x1 && x <= x2 && y >= y1 && y <= y2; }
};

ZoneRect zoneRect(OFX::Double2DParam* center, OFX::DoubleParam* size, OFX::Clip* src, double time) {
  double cx = 0.0, cy = 0.0, s = 0.0;
  center->getValueAtTime(time, cx, cy);
  size->getValueAtTime(time, s);
  const OfxRectD rod = src->getRegionOfDefinition(time);
  const double half = 0.5 * s * (rod.x2 - rod.x1);
  return {cx - half, cy - half, cx + half, cy + half};
}

// ---------------------------------------------------------------------------
// Render: RGB multiplied by a test gain, alpha unchanged (float RGBA only).

class GainProcessor : public OFX::ImageProcessor {
 public:
  GainProcessor(OFX::ImageEffect& effect, OFX::Image* src, float gain)
      : OFX::ImageProcessor(effect), src_(src), gain_(gain) {}

  void multiThreadProcessImages(OfxRectI window) override {
    for (int y = window.y1; y < window.y2; ++y) {
      if (_effect.abort()) break;
      float* dst = static_cast<float*>(_dstImg->getPixelAddress(window.x1, y));
      if (dst == nullptr) continue;
      for (int x = window.x1; x < window.x2; ++x, dst += 4) {
        const float* s = src_ ? static_cast<const float*>(src_->getPixelAddress(x, y)) : nullptr;
        if (s == nullptr) {
          dst[0] = dst[1] = dst[2] = dst[3] = 0.0f;
          continue;
        }
        dst[0] = s[0] * gain_;
        dst[1] = s[1] * gain_;
        dst[2] = s[2] * gain_;
        dst[3] = s[3];
      }
    }
  }

 private:
  OFX::Image* src_;
  float gain_;
};

// ---------------------------------------------------------------------------
// The effect instance.

class ZoneMatchPlugin : public OFX::ImageEffect {
 public:
  explicit ZoneMatchPlugin(OfxImageEffectHandle handle) : ImageEffect(handle) {
    dstClip_ = fetchClip(kOfxImageEffectOutputClipName);
    srcClip_ = fetchClip(kOfxImageEffectSimpleSourceClipName);
    gain_ = fetchDoubleParam(kParamGain);
    zoneCenter_ = fetchDouble2DParam(kParamZoneCenter);
    zoneSize_ = fetchDoubleParam(kParamZoneSize);
    report_ = fetchStringParam(kParamReport);
    logLine("instance created");
  }

  void render(const OFX::RenderArguments& args) override {
    std::unique_ptr<OFX::Image> dst(dstClip_->fetchImage(args.time));
    if (!dst) OFX::throwSuiteStatusException(kOfxStatFailed);
    std::unique_ptr<OFX::Image> src(srcClip_->fetchImage(args.time));

    const bool dstOk = dst->getPixelDepth() == OFX::eBitDepthFloat &&
                       dst->getPixelComponents() == OFX::ePixelComponentRGBA;
    const bool srcOk = !src || (src->getPixelDepth() == OFX::eBitDepthFloat &&
                                src->getPixelComponents() == OFX::ePixelComponentRGBA);
    if (!dstOk || !srcOk) OFX::throwSuiteStatusException(kOfxStatErrUnsupported);

    double gain = 1.0;
    gain_->getValueAtTime(args.time, gain);

    if (!firstRenderLogged_.exchange(true)) {
      const OfxRectI b = dst->getBounds();
      logLine(format("first render: t=%g window=[%d,%d]-[%d,%d] bounds=[%d,%d]-[%d,%d] "
                     "renderScale=%.3f,%.3f gain=%.3f",
                     args.time, args.renderWindow.x1, args.renderWindow.y1, args.renderWindow.x2,
                     args.renderWindow.y2, b.x1, b.y1, b.x2, b.y2, args.renderScale.x,
                     args.renderScale.y, gain));
    }

    GainProcessor processor(*this, src.get(), static_cast<float>(gain));
    processor.setDstImg(dst.get());
    processor.setRenderWindow(args.renderWindow);
    processor.process();
  }

  void changedParam(const OFX::InstanceChangedArgs& args, const std::string& paramName) override {
    if (paramName == kParamAnalyse) {
      analyse(args.time);
    } else if (paramName == kParamZoneCenter || paramName == kParamZoneSize) {
      redrawOverlays();
    }
  }

 private:
  // P0 test: can the source image be read from instanceChanged?
  void analyse(double time) {
    std::string report;
    try {
      std::unique_ptr<OFX::Image> src(srcClip_->fetchImage(time));
      if (!src) {
        report = "READ REFUSED: fetchImage returned no image outside of a render";
      } else if (src->getPixelDepth() != OFX::eBitDepthFloat ||
                 src->getPixelComponents() != OFX::ePixelComponentRGBA) {
        report = "READ OK but unexpected pixel format (expected float RGBA)";
      } else {
        report = measure(*src, time);
      }
    } catch (const std::exception& e) {
      report = std::string("READ FAILED: ") + e.what();
    } catch (...) {
      report = "READ FAILED: unknown exception";
    }
    report_->setValue(report);
    logLine("analyse: " + report);
    sendMessage(OFX::Message::eMessageMessage, "", "ZoneMatch - " + report);
  }

  std::string measure(OFX::Image& src, double time) {
    const ZoneRect z = zoneRect(zoneCenter_, zoneSize_, srcClip_, time);
    const OfxPointD rs = src.getRenderScale();
    const double par = src.getPixelAspectRatio() > 0.0 ? src.getPixelAspectRatio() : 1.0;
    const OfxRectI b = src.getBounds();

    // canonical -> pixel coordinates, clamped to the image bounds
    const int px1 = std::max(b.x1, static_cast<int>(z.x1 * rs.x / par));
    const int px2 = std::min(b.x2, static_cast<int>(z.x2 * rs.x / par));
    const int py1 = std::max(b.y1, static_cast<int>(z.y1 * rs.y));
    const int py2 = std::min(b.y2, static_cast<int>(z.y2 * rs.y));

    double sum[3] = {0.0, 0.0, 0.0};
    long count = 0;
    for (int y = py1; y < py2; ++y) {
      for (int x = px1; x < px2; ++x) {
        const float* p = static_cast<const float*>(src.getPixelAddress(x, y));
        if (p == nullptr) continue;
        sum[0] += p[0];
        sum[1] += p[1];
        sum[2] += p[2];
        ++count;
      }
    }
    double cx = 0.0, cy = 0.0;
    zoneCenter_->getValueAtTime(time, cx, cy);
    if (count == 0) {
      return format("READ OK, zone empty: center=(%.1f, %.1f) pixels=[%d,%d]-[%d,%d] "
                    "bounds=[%d,%d]-[%d,%d]",
                    cx, cy, px1, py1, px2, py2, b.x1, b.y1, b.x2, b.y2);
    }
    return format("READ OK: mean RGB = %.4f %.4f %.4f over %ld px | center=(%.1f, %.1f) "
                  "pixels=[%d,%d]-[%d,%d] bounds=[%d,%d]-[%d,%d] scale=%.3f",
                  sum[0] / count, sum[1] / count, sum[2] / count, count, cx, cy, px1, py1, px2,
                  py2, b.x1, b.y1, b.x2, b.y2, rs.x);
  }

  OFX::Clip* dstClip_ = nullptr;
  OFX::Clip* srcClip_ = nullptr;
  OFX::DoubleParam* gain_ = nullptr;
  OFX::Double2DParam* zoneCenter_ = nullptr;
  OFX::DoubleParam* zoneSize_ = nullptr;
  OFX::StringParam* report_ = nullptr;
  std::atomic<bool> firstRenderLogged_{false};
};

// ---------------------------------------------------------------------------
// Viewer overlay: the zone square, dragged by its inside.

class ZoneOverlay : public OFX::OverlayInteract {
 public:
  ZoneOverlay(OfxInteractHandle handle, OFX::ImageEffect* effect) : OFX::OverlayInteract(handle) {
    center_ = effect->fetchDouble2DParam(kParamZoneCenter);
    size_ = effect->fetchDoubleParam(kParamZoneSize);
    src_ = effect->fetchClip(kOfxImageEffectSimpleSourceClipName);
  }

  bool draw(const OFX::DrawArgs& args) override {
    const ZoneRect z = zoneRect(center_, size_, src_, args.time);
    const double cx = 0.5 * (z.x1 + z.x2);
    const double cy = 0.5 * (z.y1 + z.y2);
    const double tick = 6.0 / args.pixelScale.x;

    glPushAttrib(GL_CURRENT_BIT | GL_LINE_BIT);
    glLineWidth(2.0f);
    if (dragging_) {
      glColor3f(1.0f, 1.0f, 1.0f);
    } else {
      glColor3f(1.0f, 0.85f, 0.0f);
    }
    glBegin(GL_LINE_LOOP);
    glVertex2d(z.x1, z.y1);
    glVertex2d(z.x2, z.y1);
    glVertex2d(z.x2, z.y2);
    glVertex2d(z.x1, z.y2);
    glEnd();
    glBegin(GL_LINES);
    glVertex2d(cx - tick, cy);
    glVertex2d(cx + tick, cy);
    glVertex2d(cx, cy - tick);
    glVertex2d(cx, cy + tick);
    glEnd();
    glPopAttrib();
    return true;
  }

  bool penDown(const OFX::PenArgs& args) override {
    const ZoneRect z = zoneRect(center_, size_, src_, args.time);
    if (!z.contains(args.penPosition.x, args.penPosition.y)) return false;
    double cx = 0.0, cy = 0.0;
    center_->getValueAtTime(args.time, cx, cy);
    offsetX_ = args.penPosition.x - cx;
    offsetY_ = args.penPosition.y - cy;
    dragging_ = true;
    _effect->beginEditBlock("Move zone");
    _effect->redrawOverlays();
    return true;
  }

  bool penMotion(const OFX::PenArgs& args) override {
    if (!dragging_) return false;
    center_->setValue(args.penPosition.x - offsetX_, args.penPosition.y - offsetY_);
    _effect->redrawOverlays();
    return true;
  }

  bool penUp(const OFX::PenArgs& args) override {
    if (!dragging_) return false;
    center_->setValue(args.penPosition.x - offsetX_, args.penPosition.y - offsetY_);
    dragging_ = false;
    _effect->endEditBlock();
    _effect->redrawOverlays();
    return true;
  }

 private:
  OFX::Double2DParam* center_ = nullptr;
  OFX::DoubleParam* size_ = nullptr;
  OFX::Clip* src_ = nullptr;
  bool dragging_ = false;
  double offsetX_ = 0.0;
  double offsetY_ = 0.0;
};

class ZoneOverlayDescriptor
    : public OFX::DefaultEffectOverlayDescriptor<ZoneOverlayDescriptor, ZoneOverlay> {};

}  // namespace

// ---------------------------------------------------------------------------
// Factory: description of the plugin and of its parameters.

mDeclarePluginFactory(ZoneMatchFactory, { logLine("plugin loaded"); }, {});

void ZoneMatchFactory::describe(OFX::ImageEffectDescriptor& desc) {
  logLine("describe");
  desc.setLabels("ZoneMatch", "ZoneMatch", "ZoneMatch");
  desc.setPluginGrouping("ZoneMatch");
  desc.setPluginDescription(std::string(kAttribution) +
                            ". Matches the colour of two shots from reference zones. "
                            "P0 skeleton: test gain, one zone, Analyse button.");
  desc.addSupportedContext(OFX::eContextFilter);
  desc.addSupportedBitDepth(OFX::eBitDepthFloat);
  desc.setSingleInstance(false);
  desc.setHostFrameThreading(false);
  desc.setSupportsMultiResolution(true);
  desc.setSupportsTiles(false);
  desc.setTemporalClipAccess(false);
  desc.setRenderTwiceAlways(false);
  desc.setSupportsMultipleClipPARs(false);
  desc.setOverlayInteractDescriptor(new ZoneOverlayDescriptor);
}

void ZoneMatchFactory::describeInContext(OFX::ImageEffectDescriptor& desc, OFX::ContextEnum) {
  OFX::ClipDescriptor* src = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
  src->addSupportedComponent(OFX::ePixelComponentRGBA);
  src->setTemporalClipAccess(false);
  src->setSupportsTiles(false);
  src->setIsMask(false);

  OFX::ClipDescriptor* dst = desc.defineClip(kOfxImageEffectOutputClipName);
  dst->addSupportedComponent(OFX::ePixelComponentRGBA);
  dst->setSupportsTiles(false);

  OFX::DoubleParamDescriptor* gain = desc.defineDoubleParam(kParamGain);
  gain->setLabels("Test gain", "Test gain", "Test gain");
  gain->setHint("P0 test: multiplies RGB, to check that the plugin renders.");
  gain->setDefault(1.0);
  gain->setRange(0.0, 4.0);
  gain->setDisplayRange(0.0, 2.0);

  OFX::Double2DParamDescriptor* center = desc.defineDouble2DParam(kParamZoneCenter);
  center->setLabels("Zone 1 centre", "Zone 1 centre", "Zone 1 centre");
  center->setHint("Centre of the reference zone. Drag the square in the viewer.");
  center->setDoubleType(OFX::eDoubleTypeXYAbsolute);
  center->setDefaultCoordinateSystem(OFX::eCoordinatesNormalised);
  center->setDefault(0.5, 0.5);
  center->setAnimates(false);

  OFX::DoubleParamDescriptor* size = desc.defineDoubleParam(kParamZoneSize);
  size->setLabels("Zone 1 size", "Zone 1 size", "Zone 1 size");
  size->setHint("Side of the square zone, as a fraction of the image width.");
  size->setDefault(0.1);
  size->setRange(0.005, 1.0);
  size->setDisplayRange(0.01, 0.5);
  size->setAnimates(false);

  OFX::PushButtonParamDescriptor* analyse = desc.definePushButtonParam(kParamAnalyse);
  analyse->setLabels("Analyse", "Analyse", "Analyse");
  analyse->setHint("Reads the source image and measures the zone (P0 test).");

  OFX::StringParamDescriptor* report = desc.defineStringParam(kParamReport);
  report->setLabels("Report", "Report", "Report");
  report->setStringType(OFX::eStringTypeSingleLine);
  report->setEvaluateOnChange(false);
  report->setAnimates(false);
  report->setEnabled(false);
}

OFX::ImageEffect* ZoneMatchFactory::createInstance(OfxImageEffectHandle handle, OFX::ContextEnum) {
  return new ZoneMatchPlugin(handle);
}

namespace OFX {
namespace Plugin {
void getPluginIDs(OFX::PluginFactoryArray& ids) {
  static ZoneMatchFactory factory(kPluginId, kVersionMajor, kVersionMinor);
  ids.push_back(&factory);
}
}  // namespace Plugin
}  // namespace OFX
