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

#include <functional>
#include "common.h"
#include "ICvrClipAvailableCallback.h"

enum class FrameWriterError {
    None,
    InvalidFrame,
    AVOFCMemoryError,
    AVAudioFilterNotFoundError,
    AVAudioFilterAllocationError,
    AVAudioFilterSendError,
    AVFileOpenError,
    AVHeaderWriteError,
    Unknown
};

// Interface for writing frames to a container
class IFrameWriter {
public:
    virtual ~IFrameWriter() = default;
    virtual void initWriter( const frameConfig& frameConfig ) = 0;
    virtual FrameWriterError writeFrameToContainer( const EncodedFrame&& encodedFrame ) = 0;
    virtual void toggleAudio(audioStatus val) = 0;

    //callback api's
    virtual void SetClipAvailabeCallback(ICvrClipAvailableCallback* frameAvailabecallback) = 0 ;
};
