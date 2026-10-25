#include "awa_light_effect.h"

#include "esphome/core/log.h"

namespace esphome::hyperhdr_awa {

static const char *const TAG = "hyperhdr_awa.effect";

HyperHdrAwaLightEffect::HyperHdrAwaLightEffect(const char *name) : AddressableLightEffect(name) {}

void HyperHdrAwaLightEffect::start() {
  AddressableLightEffect::start();

  auto *hub = HyperHdrAwa::get_instance();
  if (hub == nullptr) {
    ESP_LOGE(TAG, "No 'hyperhdr_awa:' component is configured; add it to the top level of your YAML");
    return;
  }
  hub->attach(this->get_addressable_());
}

void HyperHdrAwaLightEffect::stop() {
  if (auto *hub = HyperHdrAwa::get_instance())
    hub->detach();

  AddressableLightEffect::stop();
}

void HyperHdrAwaLightEffect::apply(light::AddressableLight &it, const Color &current_color) {
  auto *hub = HyperHdrAwa::get_instance();
  if (hub == nullptr || !hub->consume_idle_transition())
    return;

  // Hand the strip back: repaint it with the Home Assistant colour instead of leaving the last ambient frame
  // on screen. The addressable light's own correction applies, so brightness and gamma behave normally again.
  const Color color = light::color_from_light_color_values(this->state_->current_values);
  for (auto view : it)
    view = color;
  it.schedule_show();
}

}  // namespace esphome::hyperhdr_awa
