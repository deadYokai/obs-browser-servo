#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <obs-servo-embed.hpp>

ObsServo *obs_browser_get_servo();

void obs_browser_destroy_servo();

class BrowserClient {
public:
	BrowserClient(uint32_t width, uint32_t height, const std::string &url);
	~BrowserClient();

	BrowserClient(const BrowserClient &) = delete;
	BrowserClient &operator=(const BrowserClient &) = delete;

	bool IsValid() const { return webview_ != nullptr; }

	void Resize(uint32_t width, uint32_t height);

	bool Tick();

	uint32_t Width() const { return width_; }
	uint32_t Height() const { return height_; }

	const uint8_t *PixelBuffer() const { return pixel_buffer_.data(); }
	size_t PixelBufferSize() const { return pixel_buffer_.size(); }

private:
	ObsServoWebView *webview_ = nullptr;
	uint32_t width_ = 0;
	uint32_t height_ = 0;
	std::vector<uint8_t> pixel_buffer_;
};
