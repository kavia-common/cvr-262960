/**
##########################################################################
# If not stated otherwise in this file or this component's LICENSE
# file the following copyright and licenses apply:
#
# Copyright 2024 RDK Management
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
# http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
##########################################################################
**/
#pragma once

#include <string>
#include <cstring>
#include <memory>
#include <cstdint>
#include <iostream>

enum class VideoAudioframeType : uint8_t {
    VIDEO_IDR_FRAME = 0,
    VIDEO_I_FRAME = 1,
    VIDEO_P_FRAME = 2,
    VIDEO_B_FRAME = 3,
    VIDEO_EOF = 4, //Custom AVCVRFrame Type to Indicate end of fragment
    AUDIO_FRAME = 5
};

enum class apiStatus : int8_t {
    API_SUCCESS = 0,
    API_FAILURE
};

enum class audioStatus : int8_t {
    AUDIO_DISABLED = 0,
    AUDIO_ENABLED
};

struct frameConfig {
    audioStatus _audioStatus;
    uint32_t _segmentLength;
};

// Define a structure to represent a frame
struct AVCVRFrame {
    //std::unique_ptr<uint8_t[]> frameData;
    uint8_t* frameData;
    size_t frameSize;
    
    // Constructor to initialize the frame with data
    AVCVRFrame(const uint8_t* data, size_t size) : frameSize(size) {
        frameData = new uint8_t[size];
        memset(frameData, 0, size);
        memcpy(frameData, data, size);
    }

    AVCVRFrame(const AVCVRFrame&) = delete;
    AVCVRFrame& operator=(const AVCVRFrame&) = delete;

    // Move constructor
    AVCVRFrame(AVCVRFrame&& other) noexcept
        : frameData(nullptr), frameSize(0) {
        // Transfer ownership of resources from 'other' to 'this'
        std::swap(frameData, other.frameData);
        std::swap(frameSize, other.frameSize);
    }

    // Assignment operator
    AVCVRFrame& operator=(AVCVRFrame&& other) noexcept {
        if (this != &other) {
            // Release resources owned by 'this'
            delete[] frameData;

            // Transfer ownership of resources from 'other' to 'this'
            frameData = nullptr;
            frameSize = 0;
            std::swap(frameData, other.frameData);
            std::swap(frameSize, other.frameSize);
        }
        return *this;
    }

    // Destructor
    ~AVCVRFrame() {
        delete[] frameData;
    }
};

// EncodedFrame structure to hold encoded frame data
struct EncodedFrame {
    EncodedFrame() {}
    uint16_t frameWidth;                // unit is pixel
    uint16_t frameHeight;               // unit is pixel
    VideoAudioframeType  frameType;     // refer to enum iav_pic_type
    uint32_t frameRate;                 // 1~30
    uint32_t frameTimestamp;            // AVCVRFrame timestamp, in milliseconds
    uint64_t frameArmPTS;               // AVCVRFrame Arm PTS
    uint32_t videoframeNumber;          // Video AVCVRFrame Number
    uint32_t audioframeNumber;          // Audio AVCVRFrame Number
    uint32_t frameNumber;               // AVCVRFrame Number
    uint32_t audioSampleRate;           // AudioFrame Sample Rate
    std::string clipName;               // AVCVRFrame belongs to this clip
    std::unique_ptr<AVCVRFrame> frame;        // AVCVRFrame struct to hold a frame
} ;

struct _InitConfig
{
    bool _isAudioEnabled;
    bool _isFrameDumpEnabled;
    uint8_t _streamID;
    std::string _uploadURL;
    std::string _authToken;
};

