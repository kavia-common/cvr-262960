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

#include <stdlib.h>
#include <unistd.h>
#include <getopt.h>
#include <iostream>
#include <cstdlib>
#ifdef BREAKPAD
#include "breakpadwrap.h"
#endif

#include "CvrManager.h"
#include "rdk_debug.h"


/** @description: main
 *  @return: int
 */
int main(int argc, char *argv[])
{
    const char* debugConfigFile = NULL;
    const char* configFilePath = NULL;
    int itr=0;

    // Init signal handler

    _InitConfig mConfig = {};
    mConfig._isAudioEnabled = false ; 
    mConfig._isFrameDumpEnabled = false ; 

    uint64_t storageMemory=0;
    while (itr < argc) {
        if(strcmp(argv[itr],"--debugconfig")==0) {
            itr++;
            if (itr < argc) {
                debugConfigFile = argv[itr];
            }
            else {
                break;
            }
        }

        if(strcmp(argv[itr],"--configFilePath")==0) {
            itr++;
            if (itr < argc) {
                configFilePath = argv[itr];
            }
            else {
                break;
            }
        }

        if(strcmp(argv[itr],"--audio")==0) {
            itr++;
            if (itr < argc) {
                mConfig._isAudioEnabled = static_cast<bool> (atoi(argv[itr]));
            } else {
                break;
            }
        }

        if(strcmp(argv[itr],"--dump")==0) {
            itr++;
            if (itr < argc) {
                mConfig._isFrameDumpEnabled  = static_cast<bool> (atoi(argv[itr]));
            }
            else {
                break;
            }
        }

        if(strcmp(argv[itr],"--uploadurl")==0) {
            itr++;
            if (itr < argc) {
                mConfig._uploadURL  = std::string(static_cast<const char *>(argv[itr]));
            }
            else {
                break;
            }
        }

        if(strcmp(argv[itr],"--auth")==0) {
            itr++;
            if (itr < argc) {
                mConfig._authToken  = std::string(static_cast<const char *>(argv[itr]));
            }
            else {
                break;
            }
        }
        itr++;
    }

    if(rdk_logger_init(debugConfigFile) == 0) {
        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d) rdk logger enabled \n", __FUNCTION__,__LINE__);
    }

    /* Registering callback function for Breakpadwrap Function */
#ifdef BREAKPAD
    sleep(1);
    BreakPadWrapExceptionHandler eh;
    eh = newBreakPadWrapExceptionHandler();
#endif
    // Create a manager and start the processing flow
    CvrManager cvrManager(mConfig);
    int ret = cvrManager.Init();
    //main loop
    if( 0 == ret ) {
        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): %s CVR Init Success ! \n", __FUNCTION__, __LINE__, argv[0]);
        cvrManager.Start();
        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): %s CVR Start Success ! \n", __FUNCTION__, __LINE__, argv[0]);

        //upon exit of main loop close cvrManager
        cvrManager.Close();
        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): %s CVR Close Success ! \n", __FUNCTION__, __LINE__, argv[0]);
        sleep(1);
    }
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): %s exit! \n", __FUNCTION__, __LINE__, argv[0]);
    exit(0);
}
