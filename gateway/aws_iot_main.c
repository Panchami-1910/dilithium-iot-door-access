/*
 * Copyright (c) 2020 Bouffalolab.
 *
 * This file is part of
 *     *** Bouffalolab Software Dev Kit ***
 *      (see www.bouffalolab.com).
 *
 * Redistribution and use in source and binary forms, with or without modification,
 * are permitted provided that the following conditions are met:
 *   1. Redistributions of source code must retain the above copyright notice,
 *      this list of conditions and the following disclaimer.
 *   2. Redistributions in binary form must reproduce the above copyright notice,
 *      this list of conditions and the following disclaimer in the documentation
 *      and/or other materials provided with the distribution.
 *   3. Neither the name of Bouffalo Lab nor the names of its contributors
 *      may be used to endorse or promote products derived from this software
 *      without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 * CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <unistd.h>
#include <string.h>
#include <limits.h>

#include <FreeRTOS.h>
#include <task.h>

#include <vfs.h>
#include <fs/vfs_romfs.h>

#include "aws_iot_config.h"
#include "aws_iot_log.h"
#include "aws_iot_version.h"
#include "aws_iot_mqtt_client_interface.h"
#include "aws_iot_shadow_interface.h"

#if 0
#define USR_AWS_IOT_ROOT_CA_FILENAME       "/romfs/aws/root-CA.crt" ///< Root CA file name
#define USR_AWS_IOT_CERTIFICATE_FILENAME   "/romfs/aws/certificate.pem.crt" ///< device signed certificate file name
#define USR_AWS_IOT_PRIVATE_KEY_FILENAME   "/romfs/aws/private.pem.key" ///< Device private key filename
#else
/* Credentials removed before publishing.
 * Paste your own AWS IoT certificates/key here (PEM, one quoted line per row, ending in \r\n).
 * Never commit real keys. */
#define USR_AWS_IOT_ROOT_CA_FILENAME       "PASTE_AMAZON_ROOT_CA_PEM_HERE"
#define USR_AWS_IOT_CERTIFICATE_FILENAME   "PASTE_DEVICE_CERTIFICATE_PEM_HERE"
#define USR_AWS_IOT_PRIVATE_KEY_FILENAME   "PASTE_DEVICE_PRIVATE_KEY_PEM_HERE"
#endif
#define USR_AWS_IOT_CONFIG_FILE        "/romfs/aws/config" ///< Device private key filename
#define AWS_IOT_MQTT_HOST              "YOUR_ENDPOINT-ats.iot.YOUR_REGION.amazonaws.com"
#define AWS_IOT_MQTT_PORT              443 ///< default port for MQTT/S
#define AWS_IOT_MQTT_CLIENT_ID         "YOUR_THING_NAME"
#define AWS_IOT_MY_THING_NAME          "YOUR_THING_NAME"

#define ROOMTEMPERATURE_UPPERLIMIT 32.0f
#define ROOMTEMPERATURE_LOWERLIMIT 25.0f
#define STARTING_ROOMTEMPERATURE ROOMTEMPERATURE_LOWERLIMIT

#define MAX_LENGTH_OF_UPDATE_JSON_BUFFER 200
static void simulateRoomTemperature(float *pRoomTemperature) {
    static float deltaChange;

    if(*pRoomTemperature >= ROOMTEMPERATURE_UPPERLIMIT) {
        deltaChange = -0.5f;
    } else if(*pRoomTemperature <= ROOMTEMPERATURE_LOWERLIMIT) {
        deltaChange = 0.5f;
    }

    *pRoomTemperature += deltaChange;
}

static bool shadowUpdateInProgress;

void ShadowUpdateStatusCallback(const char *pThingName, ShadowActions_t action, Shadow_Ack_Status_t status,
                                const char *pReceivedJsonDocument, void *pContextData) {
    IOT_UNUSED(pThingName);
    IOT_UNUSED(action);
    IOT_UNUSED(pReceivedJsonDocument);
    IOT_UNUSED(pContextData);

    shadowUpdateInProgress = false;

    if(SHADOW_ACK_TIMEOUT == status) {
        printf("Update timed out\r\n");
    } else if(SHADOW_ACK_REJECTED == status) {
        printf("Update rejected\r\n");
    } else if(SHADOW_ACK_ACCEPTED == status) {
        printf("Update accepted\r\n");
    }
}

void windowActuate_Callback(const char *pJsonString, uint32_t JsonStringDataLen, jsonStruct_t *pContext) {
    IOT_UNUSED(pJsonString);
    IOT_UNUSED(JsonStringDataLen);

    if(pContext != NULL) {
        printf("Delta - Window state changed to %d\r\n", *(bool *) (pContext->pData));
    }
}

static int _update_mqtt_config(ShadowInitParameters_t *sp, ShadowConnectParameters_t *scp)
{
    int fd, len;
    char *c_ptr;
    romfs_filebuf_t filebuf;
    char port[8];

    fd = aos_open(USR_AWS_IOT_CONFIG_FILE, 0);
    if (fd < 0) {
        printf("Open config file %s failed\r\n", USR_AWS_IOT_CONFIG_FILE);
        return -1;
    }
    aos_ioctl(fd, IOCTL_ROMFS_GET_FILEBUF, (long unsigned int)&filebuf);
    c_ptr = filebuf.buf;

    /*get host URL*/
    len = 0;
    while (*c_ptr != '\n' && *c_ptr != '\r') {
        c_ptr++;
        len++;
    }
    printf("URL len is %d,", len);
    sp->pHost = pvPortMalloc(len);
    if (NULL == sp->pHost) {
        //TODO use ASSERT here
        printf("NULL pHost %d\r\n", __LINE__);
        while (1) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
    memcpy(sp->pHost, c_ptr - len, len);
    sp->pHost[len] = '\0';
    printf(" URL:%s\r\n", sp->pHost);

    /*get host port*/
    while (*c_ptr == '\n' || *c_ptr == '\r') {
        c_ptr++;
    }
    len = 0;
    while (*c_ptr != '\n' && *c_ptr != '\r') {
        c_ptr++;
        len++;
    }
    printf("port len is %d", len);
    if (len > 5) {
        printf("Too long port\r\n");
        while (1) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
    memcpy(port, c_ptr - len, len);
    port[len] = '\0';
    sp->port = atoi(port);
    printf(", port is %d\r\n", sp->port);

    sp->pClientCRT = USR_AWS_IOT_CERTIFICATE_FILENAME;
    sp->pClientKey = USR_AWS_IOT_PRIVATE_KEY_FILENAME;
    sp->pRootCA = USR_AWS_IOT_ROOT_CA_FILENAME;
    sp->enableAutoReconnect = false;
    sp->disconnectHandler = NULL;

    /*get thing id*/
    while (*c_ptr == '\n' || *c_ptr == '\r') {
        c_ptr++;
    }
    len = 0;
    while (*c_ptr != '\n' && *c_ptr != '\r') {
        c_ptr++;
        len++;
    }
    printf("thing id len is %d", len);
    scp->pMqttClientId = pvPortMalloc(len);
    if (NULL == scp->pMqttClientId) {
        //TODO use ASSERT here
        printf("NULL pMqttClientId %d\r\n", __LINE__);
        while (1) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
    memcpy((void*)scp->pMqttClientId, c_ptr - len, len);
    ((char*)scp->pMqttClientId)[len] = '\0';
    printf(", THING ID is %s\r\n", scp->pMqttClientId);
    scp->mqttClientIdLen = strlen(scp->pMqttClientId);

    /*get thing name*/
    while (*c_ptr == '\n' || *c_ptr == '\r') {
        c_ptr++;
    }
    len = 0;
    while (*c_ptr != '\n' && *c_ptr != '\r') {
        c_ptr++;
        len++;
    }
    printf("thing name len is %d", len);
    scp->pMyThingName = pvPortMalloc(len);
    if (NULL == scp->pMyThingName) {
        //TODO use ASSERT here
        printf("NULL pMyThingName %d\r\n", __LINE__);
        while (1) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
    memcpy((void*)scp->pMyThingName, c_ptr - len, len);
    ((char*)scp->pMyThingName)[len] = '\0';
    printf(", THING name is %s\r\n", scp->pMyThingName);

    aos_close(fd);
    return 0;
}

static int _update_mqtt_config_default(ShadowInitParameters_t *sp, ShadowConnectParameters_t *scp)
{
    sp->pHost = AWS_IOT_MQTT_HOST;
    printf(" URL:%s\r\n", sp->pHost);

    sp->port = AWS_IOT_MQTT_PORT;
    printf(", port is %d\r\n", sp->port);

    sp->pClientCRT = USR_AWS_IOT_CERTIFICATE_FILENAME;
    sp->pClientKey = USR_AWS_IOT_PRIVATE_KEY_FILENAME;
    sp->pRootCA = USR_AWS_IOT_ROOT_CA_FILENAME;
    sp->enableAutoReconnect = false;
    sp->disconnectHandler = NULL;

    scp->pMqttClientId = AWS_IOT_MQTT_CLIENT_ID;
    printf(", THING ID is %s\r\n", scp->pMqttClientId);
    scp->mqttClientIdLen = strlen(scp->pMqttClientId);

    printf("thing name len is %d", strlen(AWS_IOT_MY_THING_NAME));
    scp->pMyThingName = AWS_IOT_MY_THING_NAME;
    printf(", THING name is %s\r\n", scp->pMyThingName);

    return 0;
}

void aws_main_entry([[gnu::unused]] void *param)
{
    IoT_Error_t rc = FAILURE;
    ShadowInitParameters_t sp = ShadowInitParametersDefault;
    ShadowConnectParameters_t scp = ShadowConnectParametersDefault;

    char JsonDocumentBuffer[MAX_LENGTH_OF_UPDATE_JSON_BUFFER];
    size_t sizeOfJsonDocumentBuffer = sizeof(JsonDocumentBuffer) / sizeof(JsonDocumentBuffer[0]);
    float temperature = 0.0;

    bool windowOpen = false;
    jsonStruct_t windowActuator;
    windowActuator.cb = windowActuate_Callback;
    windowActuator.pData = &windowOpen;
    windowActuator.pKey = "windowOpen";
    windowActuator.type = SHADOW_JSON_BOOL;
    windowActuator.dataLength = sizeof(bool);

    jsonStruct_t temperatureHandler;
    temperatureHandler.cb = NULL;
    temperatureHandler.pKey = "temperature";
    temperatureHandler.pData = &temperature;
    temperatureHandler.type = SHADOW_JSON_FLOAT;
    temperatureHandler.dataLength = sizeof(float);

    printf("AWS IoT SDK Version %d.%d.%d-%s\r\n", VERSION_MAJOR, VERSION_MINOR, VERSION_PATCH, VERSION_TAG);

    // initialize the mqtt client
    AWS_IoT_Client mqttClient;

    if (_update_mqtt_config(&sp, &scp)) {
        _update_mqtt_config_default(&sp, &scp);
    }
    printf("Shadow Init\r\n");
    rc = aws_iot_shadow_init(&mqttClient, &sp);
    if(SUCCESS != rc) {
        printf("aws_iot_shadow_init returned error %d, aborting...\r\n", rc);
        while (1) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    printf("Shadow Connect\r\n");
    rc = aws_iot_shadow_connect(&mqttClient, &scp);
    if(SUCCESS != rc) {
        printf("aws_iot_shadow_connect returned error %d, aborting...\r\n", rc);
        while (1) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    /*
     * Enable Auto Reconnect functionality. Minimum and Maximum time of Exponential backoff are set in aws_iot_config.h
     *  #AWS_IOT_MQTT_MIN_RECONNECT_WAIT_INTERVAL
     *  #AWS_IOT_MQTT_MAX_RECONNECT_WAIT_INTERVAL
     */
    rc = aws_iot_shadow_set_autoreconnect_status(&mqttClient, true);
    if(SUCCESS != rc) {
        printf("Unable to set Auto Reconnect to true - %d, aborting...\r\n", rc);
        while (1) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    rc = aws_iot_shadow_register_delta(&mqttClient, &windowActuator);

    if(SUCCESS != rc) {
        printf("Shadow Register Delta Error\r\n");
        while (1) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
    temperature = STARTING_ROOMTEMPERATURE;

    // loop and publish a change in temperature
    while(NETWORK_ATTEMPTING_RECONNECT == rc || NETWORK_RECONNECTED == rc || SUCCESS == rc) {
        rc = aws_iot_shadow_yield(&mqttClient, 200);
        if(NETWORK_ATTEMPTING_RECONNECT == rc || shadowUpdateInProgress) {
            rc = aws_iot_shadow_yield(&mqttClient, 1000);
            // If the client is attempting to reconnect, or already waiting on a shadow update,
            // we will skip the rest of the loop.
            continue;
        }
        printf("=======================================================================================\r\n");
        printf("On Device: window state %s\r\n", windowOpen ? "true" : "false");
        simulateRoomTemperature(&temperature);

        rc = aws_iot_shadow_init_json_document(JsonDocumentBuffer, sizeOfJsonDocumentBuffer);
        if(SUCCESS == rc) {
            rc = aws_iot_shadow_add_reported(JsonDocumentBuffer, sizeOfJsonDocumentBuffer, 2, &temperatureHandler,
                                             &windowActuator);
            if(SUCCESS == rc) {
                rc = aws_iot_finalize_json_document(JsonDocumentBuffer, sizeOfJsonDocumentBuffer);
                if(SUCCESS == rc) {
                    printf("Update Shadow: %s\r\n", JsonDocumentBuffer);
                    rc = aws_iot_shadow_update(&mqttClient, scp.pMyThingName, JsonDocumentBuffer,
                                               ShadowUpdateStatusCallback, NULL, 4, true);
                    shadowUpdateInProgress = true;
                }
            }
        }
        printf("*****************************************************************************************\r\n");
        printf("Stack remaining for task '%s' is %ld bytes\r\n", pcTaskGetTaskName(NULL), uxTaskGetStackHighWaterMark(NULL));

        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    if(SUCCESS != rc) {
        printf("An error occurred in the loop %d\r\n", rc);
    }

    printf("Disconnecting\r\n");
    rc = aws_iot_shadow_disconnect(&mqttClient);

    if(SUCCESS != rc) {
        printf("Disconnect error %d\r\n", rc);
    }

    vTaskDelete(NULL);
}
