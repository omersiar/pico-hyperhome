#pragma once

#include "hyperhdr_awa.h"

#include "esphome/components/light/addressable_light_effect.h"

namespace esphome::hyperhdr_awa {

/**
 * Selects the AWA receiver as the owner of an addressable light.
 *
 * While the effect is selected the strip shows what HyperHDR sends. When no valid frame arrives for
 * `idle_timeout` the light is handed back to Home Assistant: the effect remembers the transition and repaints
 * the strip with the current Home Assistant colour so the last ambient frame does not stay frozen.
 */
class HyperHdrAwaLightEffect : public light::AddressableLightEffect {
 public:
  explicit HyperHdrAwaLightEffect(const char *name);

  void start() override;
  void stop() override;
  void apply(light::AddressableLight &it, const Color &current_color) override;
};

}  // namespace esphome::hyperhdr_awa
