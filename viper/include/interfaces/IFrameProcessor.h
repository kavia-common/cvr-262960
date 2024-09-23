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

#include <cstdint>
#include "common.h"
#include "ICvrUploadStatusCallback.h"

enum class FrameProcessingError {
    None,
    InvalidFrame,
};

// Interface for frame processing
class IFrameProcessor {
public:
    virtual ~IFrameProcessor() = default;
    virtual void InitFrameProcessor(const frameConfig& frameConfig) = 0;
    virtual FrameProcessingError ProcessFrame(const EncodedFrame&& frame) = 0;
    virtual void toggleAudio(audioStatus val) = 0;
    virtual void updateFrameProcessorConfig(const _InitConfig& initConfig) = 0;

    //callback api's
    virtual void SetClipUploadStatusCallback(ICvrUploadStatusCallback* clipUploadStatusCallback) = 0;
};
