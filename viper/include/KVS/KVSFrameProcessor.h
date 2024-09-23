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

#include "IFrameProcessor.h"
#include "IFrameWriter.h"
#include "KinesisVideoProducer.h"
#include "StreamDefinition.h"
#include "CachingEndpointOnlyCallbackProvider.h"
#include <IotCertCredentialProvider.h>
#include "rdk_debug.h"

#include <stdlib.h>
#include <string.h>
#include <chrono>
//#include <Logger.h>
#include <vector>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <iostream>
#include <fstream>
#include <iomanip>
#include <ctime>
#include <chrono>
#include <queue>

//#include "kvsuploadCallback.h"
#ifdef _HAS_XSTREAM_
#include "xStreamerConsumer.h"
#endif

#if defined ( CVR_PLATFORM_RPI )
#include "cvr_daemon.h"
#endif

#if defined ( ENABLE_PIPEWIRE )
#include "pwstream.h"
#endif

#include "telemetry_busmessage_sender.h"

using namespace std;
using namespace std::chrono;
using namespace com::amazonaws::kinesis::video;
using namespace log4cplus;
using namespace std::chrono;

#ifdef __cplusplus
extern "C" {
#endif

#if !defined ( CVR_PLATFORM_RPI )
#include "event_config.h"
#endif

#include "sysUtils.h"

long compute_stats();

#ifdef __cplusplus
}
#endif

typedef struct _CustomData {
  _CustomData():
    first_frame(true),
    stream_started(false),
    stream_created(false),
    isstreamerror_reported(false),
    kinesis_video_producer(nullptr),
    gkvsclip_audio(0),
    kinesis_video_stream(nullptr) {}
 
  //kvs components
  unique_ptr<KinesisVideoProducer> kinesis_video_producer;
  shared_ptr<KinesisVideoStream> kinesis_video_stream;
  char stream_name[ MAX_STREAM_NAME_LEN ];

  uint8_t *frame_data;
  // indicate whether a video key frame has been received or not.
  volatile bool first_frame;

  //time at which EOF was pushed for a clip data to SDK
  std::chrono::system_clock::time_point clip_senttokvssdk_time;

  //last persisted clip time
  std::chrono::system_clock::time_point lastclippersisted_time;

  //Mutex needed for the condition variable for client ready locking.
  std::mutex clip_upload_mutex_;

  //Condition variable used to signal the clip has been uploaded.
  std::condition_variable clip_upload_status_var_;

  //Indicating that the clip has audio
  unsigned short gkvsclip_audio;

  // key:     trackId
  // value:   whether application has received the first frame for trackId.
  bool stream_started;
  bool stream_created;
  bool isstreamerror_reported ;
  map<uint64_t, std::string> clipmapwithtimecode;
  map<std::string, std::chrono::system_clock::time_point> clipmapwithrealtime;
  ICvrUploadStatusCallback* clipstatuscallback;
} CustomData;


// Implementation of IFrameProcessor
class KVSFrameProcessor : public IFrameProcessor {
public:
    KVSFrameProcessor();
    void InitFrameProcessor(const frameConfig& frameConfig) override ;
    FrameProcessingError ProcessFrame(const EncodedFrame&& frame) override ;
    void updateFrameProcessorConfig(const _InitConfig& initConfig) override ;
    //void SetClipAvailabeCallback(ICvrClipAvailableCallback* frameAvailabecallback) ;
    void SetClipUploadStatusCallback(ICvrUploadStatusCallback* clipUploadStatusCallback) override;
    void toggleAudio(audioStatus val) override;

private:
    bool m_iskvsInitDone;
    bool m_iskvsStreamInitDone;
    bool m_islogconfigdone;
    unsigned short m_kvsclip_audio;
    audioStatus m_audioStatus;
    CustomData m_data;
    unique_ptr<Credentials> credentials_;
    bool createkvsstream(unsigned short recreateflag);
    int  kvsInit();
    int  kvsStreamInit(unsigned short& contentchangestatus);
    void kvsStreamUnInit();
    void kinesisVideoInit();
    void kinesisVideoStreamInit();
    void kinesisVideoStreamUninit();
    void kinesisVideoStreamUninitSync();
    bool recreate_stream();
    bool reset_stream();
    void setKVSTags(std::map<string, string> &tagsmap);
    void create_kinesis_video_frame(Frame *frame, const nanoseconds &pts, const nanoseconds &dts, FRAME_FLAGS flags,
                               uint8_t *framedata, size_t len,int track_Id, uint64_t &timestamp);
};
