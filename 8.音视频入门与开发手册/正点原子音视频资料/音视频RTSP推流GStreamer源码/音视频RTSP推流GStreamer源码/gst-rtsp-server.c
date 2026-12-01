/******************************************************************
 * @projectName   gst-rtsp-server
 * @brief         GStreamer RTSP server for RV1126/RK3588/RK3568
 * @author        Deng Zhimao
 * @email         dengzhimao@alientek.com
 * @date          2026-02-03
 * @link          http://www.openedv.com/
 * @license       LGPL-2.1-or-later
 ******************************************************************/
/*
 * Copyright (C) 2026 Deng Zhimao Co., Ltd.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#include <gst/gst.h>
#include <gst/rtsp-server/rtsp-server.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

static GMainLoop *loop;

// 配置结构体
typedef struct {
    // 视频配置
    char video_device[64];
    char video_format[32];
    int width;
    int height;
    int fps;
    
    // 音频配置
    char audio_device[64];
    int sample_rate;
    int channels;
    float vorbis_quality;
    
    // 服务器配置
    int port;
    char mount[64];
} Config;

// 默认配置
static Config config = {
    // 视频配置
    .video_device = "/dev/video-camera0",
    .video_format = "NV12", 
    .width = 640,
    .height = 480,
    .fps = 30,
    
    // 音频配置
    .audio_device = "default",
    .sample_rate = 44100,
    .channels = 2,
    .vorbis_quality = 0.7,
    
    // 服务器配置
    .port = 8554,
    .mount = "/stream"
};

// 信号处理函数
static void signal_handler(int sig) {
    g_print("\nReceived signal %d, shutting down server...\n", sig);
    if (loop) {
        g_main_loop_quit(loop);
    }
}

// 打印使用说明
static void print_usage(const char *program_name) {
    g_print("RTSP Audio/Video Stream Server\n");
    g_print("Usage: %s [options]\n\n", program_name);
    
    g_print("Video Configuration:\n");
    g_print("  -d, --device PATH   Camera device path (default: %s)\n", config.video_device);
    g_print("  -f, --format FORMAT Video format (default: %s)\n", config.video_format);
    g_print("  -w, --width WIDTH   Video width (default: %d)\n", config.width);
    g_print("  -h, --height HEIGHT Video height (default: %d)\n", config.height);
    g_print("  -r, --fps FPS       Frame rate (default: %d)\n", config.fps);
    
    g_print("\nAudio Configuration:\n");
    g_print("  -a, --audio-device DEVICE  Audio device (default: %s)\n", config.audio_device);
    g_print("                       Options: default, pulsesrc, hw:0,0, etc.\n");
    g_print("  -s, --sample-rate RATE     Sample rate (default: %d)\n", config.sample_rate);
    g_print("  -c, --channels CHANNELS    Channels 1/2 (default: %d)\n", config.channels);
    g_print("  -q, --quality QUALITY      Vorbis quality 0-1 (default: %.1f)\n", config.vorbis_quality);
    g_print("  --no-audio                 Disable audio streaming\n");
    
    g_print("\nServer Configuration:\n");
    g_print("  -p, --port PORT     RTSP port (default: %d)\n", config.port);
    g_print("  -m, --mount PATH    Mount path (default: %s)\n", config.mount);
    g_print("  --help              Show this help message\n\n");
    
    g_print("Examples:\n");
    g_print("  %s -d /dev/video0 -a default           (audio+video)\n", program_name);
    g_print("  %s --no-audio                         (video only)\n", program_name);
    g_print("  %s -d /dev/video1 -f NV12 -a pulsesrc (custom config)\n", program_name);
}

// 解析命令行参数
static void parse_arguments(int argc, char *argv[]) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-d") == 0 || strcmp(argv[i], "--device") == 0) {
            if (i + 1 < argc) snprintf(config.video_device, sizeof(config.video_device), "%s", argv[++i]);
        } else if (strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "--format") == 0) {
            if (i + 1 < argc) snprintf(config.video_format, sizeof(config.video_format), "%s", argv[++i]);
        } else if (strcmp(argv[i], "-w") == 0 || strcmp(argv[i], "--width") == 0) {
            if (i + 1 < argc) config.width = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--height") == 0) {
            if (i + 1 < argc) config.height = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-r") == 0 || strcmp(argv[i], "--fps") == 0) {
            if (i + 1 < argc) config.fps = atoi(argv[++i]);
            
        } else if (strcmp(argv[i], "-a") == 0 || strcmp(argv[i], "--audio-device") == 0) {
            if (i + 1 < argc) snprintf(config.audio_device, sizeof(config.audio_device), "%s", argv[++i]);
        } else if (strcmp(argv[i], "-s") == 0 || strcmp(argv[i], "--sample-rate") == 0) {
            if (i + 1 < argc) config.sample_rate = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-c") == 0 || strcmp(argv[i], "--channels") == 0) {
            if (i + 1 < argc) config.channels = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-q") == 0 || strcmp(argv[i], "--quality") == 0) {
            if (i + 1 < argc) config.vorbis_quality = atof(argv[++i]);
        } else if (strcmp(argv[i], "--no-audio") == 0) {
            config.audio_device[0] = '\0';  // 禁用音频
            
        } else if (strcmp(argv[i], "-p") == 0 || strcmp(argv[i], "--port") == 0) {
            if (i + 1 < argc) config.port = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-m") == 0 || strcmp(argv[i], "--mount") == 0) {
            if (i + 1 < argc) {
                if (argv[i+1][0] != '/') {
                    snprintf(config.mount, sizeof(config.mount), "/%s", argv[++i]);
                } else {
                    snprintf(config.mount, sizeof(config.mount), "%s", argv[++i]);
                }
            }
            
        } else if (strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            exit(0);
        } else {
            g_printerr("Unknown option: %s\n", argv[i]);
            print_usage(argv[0]);
            exit(1);
        }
    }
}

// 检查音频参数
static void check_audio_config() {
    int has_audio = (config.audio_device[0] != '\0');
    
    if (!has_audio) {
        g_print("Audio: Disabled\n");
        return;
    }
    
    g_print("Audio device: %s\n", config.audio_device);
    
    // 检查参数
    if (config.sample_rate <= 0) {
        g_printerr("Invalid sample rate: %d. Using default: 44100\n", config.sample_rate);
        config.sample_rate = 44100;
    }
    
    if (config.channels != 1 && config.channels != 2) {
        g_printerr("Invalid channel count: %d. Must be 1 or 2. Defaulting to 2.\n", config.channels);
        config.channels = 2;
    }
    
    if (config.vorbis_quality < 0.0 || config.vorbis_quality > 1.0) {
        g_printerr("Invalid quality: %.2f. Must be 0-1. Defaulting to 0.7\n", config.vorbis_quality);
        config.vorbis_quality = 0.7;
    }
    
    g_print("Audio configuration: %dHz, %d channels, quality=%.2f\n", 
            config.sample_rate, config.channels, config.vorbis_quality);
}

// 构建GStreamer管道字符串 - 简化版本
static void build_pipeline_string(char *pipeline_str, size_t size) {
    int has_audio = (config.audio_device[0] != '\0');
    
    if (has_audio) {
        // 音频+视频管道 - 简化版本
        // 注意：移除了不必要的videoconvert和h264parse
        snprintf(pipeline_str, size,
            "( "
            // 视频管道 - pay0 (视频)
            "v4l2src device=%s ! "
            "video/x-raw,format=%s,width=%d,height=%d,framerate=%d/1 ! "
            "mpph264enc ! "
            "rtph264pay name=pay0 pt=96 "
            
            // 音频管道 - pay1（音频）
            "alsasrc device=%s ! "
            "audio/x-raw,format=S16LE,rate=%d,channels=%d ! "
            "audioconvert ! "
            "audioresample ! "
            "vorbisenc quality=%.2f ! "
            "rtpvorbispay name=pay1 pt=97 "
            ")"
            ,
            config.video_device, config.video_format, config.width, config.height, config.fps,
            config.audio_device, config.sample_rate, config.channels, config.vorbis_quality
        );
    } else {
        // 纯视频管道 - 简化版本
        snprintf(pipeline_str, size,
            "( v4l2src device=%s ! "
            "video/x-raw,format=%s,width=%d,height=%d,framerate=%d/1 ! "
            "mpph264enc ! "
            "rtph264pay name=pay0 pt=96 )",
            config.video_device, config.video_format, config.width, config.height, config.fps);
    }
}

// 获取本地IP地址
static void print_local_ips() {
    g_print("\nTo connect from another device, use:\n");
    FILE *fp = popen("ip -4 addr show | grep inet | grep -v 127.0.0.1 | awk '{print $2}' | cut -d'/' -f1", "r");
    if (fp) {
        char ip[256];
        while (fgets(ip, sizeof(ip), fp) != NULL) {
            ip[strcspn(ip, "\n")] = 0;
            g_print("  rtsp://%s:%d%s\n", ip, config.port, config.mount);
        }
        pclose(fp);
    }
    g_print("\nLocal: rtsp://localhost:%d%s\n", config.port, config.mount);
}

int main(int argc, char *argv[]) {
    GstRTSPServer *server;
    GstRTSPMountPoints *mounts;
    GstRTSPMediaFactory *factory;
    char port_str[16];
    char pipeline_str[4096];
    
    // 初始化 GStreamer
    gst_init(&argc, &argv);
    
    // 设置信号处理
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    g_print("=======================================\n");
    g_print("     RTSP Audio/Video Server v2.0\n");
    g_print("=======================================\n");
    
    // 1. 读取配置
    parse_arguments(argc, argv);
    
    // 2. 检查音频配置
    check_audio_config();
    
    // 3. 创建主事件循环
    loop = g_main_loop_new(NULL, FALSE);
    if (!loop) {
        g_printerr("Failed to create main loop\n");
        return -1;
    }
    
    // 4. 创建RTSP服务器
    server = gst_rtsp_server_new();
    if (!server) {
        g_printerr("Failed to create RTSP server\n");
        g_main_loop_unref(loop);
        return -1;
    }
    
    // 设置服务器端口
    snprintf(port_str, sizeof(port_str), "%d", config.port);
    g_object_set(server, "service", port_str, NULL);
    
    // 5. 设置挂载点和媒体工厂
    mounts = gst_rtsp_server_get_mount_points(server);
    if (!mounts) {
        g_printerr("Failed to get mount points\n");
        g_object_unref(server);
        g_main_loop_unref(loop);
        return -1;
    }
    
    factory = gst_rtsp_media_factory_new();
    if (!factory) {
        g_printerr("Failed to create media factory\n");
        g_object_unref(mounts);
        g_object_unref(server);
        g_main_loop_unref(loop);
        return -1;
    }
    
    // 6. 构建并设置GStreamer管道
    build_pipeline_string(pipeline_str, sizeof(pipeline_str));
    
    g_print("\nGStreamer Pipeline:\n%s\n\n", pipeline_str);
    
    // 设置管道，如果失败则退出
    gst_rtsp_media_factory_set_launch(factory, pipeline_str);
    
    // 允许多个客户端同时访问同一个流
    gst_rtsp_media_factory_set_shared(factory, TRUE);
    
    // 设置为实时流
    gst_rtsp_media_factory_set_latency(factory, 200);
    
    // 使用TCP传输协议，稳定性更好
    gst_rtsp_media_factory_set_protocols(factory, GST_RTSP_LOWER_TRANS_TCP);
    
    // 将工厂添加到挂载点
    gst_rtsp_mount_points_add_factory(mounts, config.mount, factory);
    
    // 清理挂载点引用
    g_object_unref(mounts);
    
    // 7. 启动RTSP服务器
    if (gst_rtsp_server_attach(server, NULL) == 0) {
        g_printerr("Failed to attach server to main context\n");
        g_object_unref(server);
        g_main_loop_unref(loop);
        return -1;
    }
    
    // 8. 输出服务器信息
    g_print("Server Configuration:\n");
    g_print("  Video: %s @ %dx%d %dfps %s\n", 
            config.video_device, config.width, config.height, config.fps, config.video_format);
    
    if (config.audio_device[0] != '\0') {
        g_print("  Audio: %s @ %dHz %dch (Vorbis quality=%.2f)\n", 
                config.audio_device, config.sample_rate, config.channels, config.vorbis_quality);
    } else {
        g_print("  Audio: Disabled\n");
    }
    
    g_print("  RTSP URL: rtsp://<IP>:%d%s\n", config.port, config.mount);
    g_print("=======================================\n");
    
    // 9. 打印本地IP地址
    print_local_ips();
    
    g_print("\nPress Ctrl+C to stop the server\n");
    g_print("=======================================\n");
    
    // 10. 运行主事件循环
    g_print("Server started successfully!\n");
    g_main_loop_run(loop);
    
    // 11. 清理资源
    g_print("\nShutting down RTSP server...\n");
    g_object_unref(server);
    g_main_loop_unref(loop);
    g_print("Server stopped\n");
    
    return 0;
}