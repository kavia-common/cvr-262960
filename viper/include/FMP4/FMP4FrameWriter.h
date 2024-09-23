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

#include "IFrameWriter.h"

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavcodec/bsf.h>
}

#include <iostream>
#include <fstream>
#include <vector>
#include <cstdint>
#include <string>
#include <fstream>
#include <sstream>

constexpr char FMP4_PATH[] = "/tmp";
constexpr uint64_t TIMEBASE = 90000;

// Implementation of IFrameWriter
class FMP4FrameWriter : public IFrameWriter {
public:
    FMP4FrameWriter();
    ~FMP4FrameWriter();
    //override api's
    void initWriter( const frameConfig& frameConfig ) override;
    FrameWriterError writeFrameToContainer( const EncodedFrame&& encodedFrame ) override ;
    void toggleAudio(audioStatus val) override;

    //callback api's
    void SetClipAvailabeCallback(ICvrClipAvailableCallback* frameAvailabecallback) override ;

private :
    std::string m_filePath;
    uint16_t m_width;
    uint16_t m_height;
    uint32_t m_fps;
    uint32_t m_sampleRate;
    uint32_t m_clipSize;
    uint8_t m_channels;
    bool m_isWriterInitailized;
    audioStatus m_audioStatus;
    int64_t m_time_base;
    ICvrClipAvailableCallback* m_clipAvailabecallback;

    std::string m_mp4DumpPath;
    std::ofstream m_mp4DumpFile;

    AVFormatContext* m_formatContext;
    AVDictionary *m_opts;
    AVStream* m_videoStream;
    AVStream* m_audioStream;
    AVBitStreamFilter* m_bsf;
    AVBSFContext* m_bsfContext;
    AVStream* addStream(AVCodecID codecId, uint32_t timeBaseNum);
    FrameWriterError writeFrame(AVPacket* packet);
    void finalize();
};
