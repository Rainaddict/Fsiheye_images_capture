#include <exception>
#include <iostream>
#include <string>

#include <gst/gst.h>

#include "dual_camera_app.hpp"
#include "utils.hpp"

int main(int argc, char* argv[]) {
    gst_init(&argc, &argv);

    std::string config_path = "cfg/config.json";
    if (argc >= 2) {
        config_path = argv[1];
    }

    try {
        dualcam::DualCameraApp app(config_path);
        return app.run();
    } catch (const std::exception& e) {
        dualcam::log_error(e.what());
        return 1;
    }
}
