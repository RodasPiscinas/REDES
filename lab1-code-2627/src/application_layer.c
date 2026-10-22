// RCOM 2026/2027
//
// Application layer protocol implementation

#include "application_layer.h"
#include "link_layer.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define APP_START 0x01
#define APP_DATA 0x02
#define APP_END 0x03
#define TLV_FILE_SIZE 0x00
#define TLV_FILE_NAME 0x01
#define DATA_HEADER_SIZE 3

static double getTimeInSeconds(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static int encodeFileSize(uint64_t fileSize, unsigned char *out)
{
    int length = 1;
    uint64_t temp = fileSize;

    while (temp > 0xFF)
    {
        temp >>= 8;
        length++;
    }

    for (int i = 0; i < length; i++)
    {
        int shift = 8 * (length - 1 - i);
        out[i] = (unsigned char)((fileSize >> shift) & 0xFF);
    }

    return length;
}

static uint64_t decodeFileSize(const unsigned char *bytes, int length)
{
    uint64_t value = 0;
    for (int i = 0; i < length; i++)
    {
        value = (value << 8) | bytes[i];
    }
    return value;
}

static int buildControlPacket(unsigned char control,
                              uint64_t fileSize,
                              const char *filename,
                              unsigned char *packet)
{
    int index = 0;
    size_t nameLength = strlen(filename);

    if (nameLength > 255)
    {
        return -1;
    }

    packet[index++] = control;

    // T = 0: file size
    packet[index++] = TLV_FILE_SIZE;
    int sizeLengthPosition = index++;
    int sizeLength = encodeFileSize(fileSize, &packet[index]);
    packet[sizeLengthPosition] = (unsigned char)sizeLength;
    index += sizeLength;

    // T = 1: file name
    packet[index++] = TLV_FILE_NAME;
    packet[index++] = (unsigned char)nameLength;
    memcpy(&packet[index], filename, nameLength);
    index += (int)nameLength;

    return index;
}

static int parseControlPacket(const unsigned char *packet,
                              int packetSize,
                              uint64_t *fileSize,
                              char *filename,
                              size_t filenameCapacity)
{
    if (packetSize < 1 || fileSize == NULL || filename == NULL || filenameCapacity == 0)
    {
        return -1;
    }

    int index = 1;
    int foundSize = FALSE;
    filename[0] = '\0';

    while (index < packetSize)
    {
        if (index + 2 > packetSize)
            return -1;

        unsigned char type = packet[index++];
        unsigned char length = packet[index++];

        if (index + length > packetSize)
            return -1;

        if (type == TLV_FILE_SIZE)
        {
            if (length == 0 || length > sizeof(uint64_t))
                return -1;
            *fileSize = decodeFileSize(&packet[index], length);
            foundSize = TRUE;
        }
        else if (type == TLV_FILE_NAME)
        {
            size_t copyLength = length;
            if (copyLength >= filenameCapacity)
                copyLength = filenameCapacity - 1;
            memcpy(filename, &packet[index], copyLength);
            filename[copyLength] = '\0';
        }

        index += length;
    }

    return foundSize ? 0 : -1;
}

static int sendFile(const char *filename)
{
    FILE *file = fopen(filename, "rb");
    if (file == NULL)
    {
        perror("fopen tx");
        return -1;
    }

    struct stat st;
    if (stat(filename, &st) < 0)
    {
        perror("stat");
        fclose(file);
        return -1;
    }

    uint64_t fileSize = (uint64_t)st.st_size;

    unsigned char controlPacket[MAX_PAYLOAD_SIZE];
    int controlPacketSize = buildControlPacket(APP_START, fileSize, filename, controlPacket);
    if (controlPacketSize < 0 || llSend(controlPacket, controlPacketSize) < 0)
    {
        printf("Error sending START packet\n");
        fclose(file);
        return -1;
    }

    unsigned char fileBuffer[MAX_PAYLOAD_SIZE - DATA_HEADER_SIZE];
    unsigned char dataPacket[MAX_PAYLOAD_SIZE];
    size_t bytesRead;

    while ((bytesRead = fread(fileBuffer, 1, sizeof(fileBuffer), file)) > 0)
    {
        dataPacket[0] = APP_DATA;
        dataPacket[1] = (unsigned char)((bytesRead >> 8) & 0xFF); // L2
        dataPacket[2] = (unsigned char)(bytesRead & 0xFF);        // L1
        memcpy(&dataPacket[DATA_HEADER_SIZE], fileBuffer, bytesRead);

        if (llSend(dataPacket, DATA_HEADER_SIZE + (int)bytesRead) < 0)
        {
            printf("Error sending DATA packet\n");
            fclose(file);
            return -1;
        }
    }

    if (ferror(file))
    {
        perror("fread");
        fclose(file);
        return -1;
    }

    fclose(file);

    controlPacketSize = buildControlPacket(APP_END, fileSize, filename, controlPacket);
    if (controlPacketSize < 0 || llSend(controlPacket, controlPacketSize) < 0)
    {
        printf("Error sending END packet\n");
        return -1;
    }

    return 0;
}

static int receiveFile(const char *outputFilename, uint64_t *receivedFileSize)
{
    FILE *file = NULL;
    int gotStart = FALSE;
    uint64_t announcedSize = 0;
    uint64_t totalReceived = 0;
    char announcedName[256] = {0};

    while (1)
    {
        unsigned char packet[MAX_PAYLOAD_SIZE];
        int packetSize = llReceive(packet);

        if (packetSize < 0)
        {
            printf("Error in llReceive\n");
            if (file != NULL)
                fclose(file);
            return -1;
        }

        if (packetSize == 0)
            continue;

        if (packet[0] == APP_START)
        {
            if (gotStart)
            {
                printf("Unexpected second START packet\n");
                if (file != NULL)
                    fclose(file);
                return -1;
            }

            if (parseControlPacket(packet, packetSize, &announcedSize,
                                   announcedName, sizeof(announcedName)) < 0)
            {
                printf("Invalid START packet\n");
                return -1;
            }

            file = fopen(outputFilename, "wb");
            if (file == NULL)
            {
                perror("fopen rx");
                return -1;
            }

            gotStart = TRUE;
        }
        else if (packet[0] == APP_DATA)
        {
            if (!gotStart || file == NULL || packetSize < DATA_HEADER_SIZE)
            {
                printf("DATA packet received before a valid START packet\n");
                if (file != NULL)
                    fclose(file);
                return -1;
            }

            int dataLength = 256 * packet[1] + packet[2];
            if (dataLength < 0 || dataLength != packetSize - DATA_HEADER_SIZE)
            {
                printf("Invalid DATA packet length\n");
                fclose(file);
                return -1;
            }

            if (fwrite(&packet[DATA_HEADER_SIZE], 1, dataLength, file) != (size_t)dataLength)
            {
                perror("fwrite");
                fclose(file);
                return -1;
            }

            totalReceived += (uint64_t)dataLength;
        }
        else if (packet[0] == APP_END)
        {
            if (!gotStart)
            {
                printf("END packet received before START\n");
                return -1;
            }

            uint64_t endSize = 0;
            char endName[256] = {0};
            if (parseControlPacket(packet, packetSize, &endSize, endName, sizeof(endName)) < 0)
            {
                printf("Invalid END packet\n");
                if (file != NULL)
                    fclose(file);
                return -1;
            }

            if (file != NULL)
            {
                fclose(file);
                file = NULL;
            }

            if (endSize != announcedSize || strcmp(endName, announcedName) != 0)
            {
                printf("START and END metadata do not match\n");
                return -1;
            }

            if (totalReceived != announcedSize)
            {
                printf("File size mismatch: expected %llu bytes, received %llu bytes\n",
                       (unsigned long long)announcedSize,
                       (unsigned long long)totalReceived);
                return -1;
            }

            *receivedFileSize = totalReceived;
            return 0;
        }
    }
}

void applicationLayer(const char *serialPort, const char *role, int baudRate,
                      int nTries, int timeout, const char *filename)
{
    LinkLayer llParameters = {
        .baudRate = baudRate,
        .nRetransmissions = nTries,
        .timeout = timeout,
    };
    strncpy(llParameters.serialPort, serialPort, sizeof(llParameters.serialPort) - 1);
    llParameters.serialPort[sizeof(llParameters.serialPort) - 1] = '\0';

    if (strcmp(role, "tx") == 0)
    {
        double startTime = getTimeInSeconds();

        if (llOpenTx(llParameters) < 0)
        {
            printf("Error opening Tx connection\n");
            return;
        }

        struct stat st;
        if (stat(filename, &st) < 0)
        {
            perror("stat");
            return;
        }
        uint64_t fileSize = (uint64_t)st.st_size;

        if (sendFile(filename) < 0)
        {
            return;
        }

        if (llCloseTx() < 0)
        {
            printf("Error closing Tx connection\n");
            return;
        }

        double elapsedTime = getTimeInSeconds() - startTime;
        double bitrate = elapsedTime > 0.0 ? (fileSize * 8.0) / elapsedTime : 0.0;
        double efficiency = baudRate > 0 ? bitrate / baudRate : 0.0;

        printf("=========================================\n");
        printf("         APPLICATION PERFORMANCE (TX)     \n");
        printf("=========================================\n");
        printf("  File Size          : %llu bytes\n", (unsigned long long)fileSize);
        printf("  Transfer Time      : %.3f seconds\n", elapsedTime);
        printf("  Throughput (R)     : %.2f bps\n", bitrate);
        printf("  Capacity (C)       : %d bps\n", baudRate);
        printf("  Efficiency (S=R/C) : %.4f (%.2f%%)\n", efficiency, efficiency * 100.0);
        printf("=========================================\n\n");
    }
    else if (strcmp(role, "rx") == 0)
    {
        double startTime = getTimeInSeconds();

        if (llOpenRx(llParameters) < 0)
        {
            printf("Error opening Rx connection\n");
            return;
        }

        uint64_t totalBytesReceived = 0;
        if (receiveFile(filename, &totalBytesReceived) < 0)
        {
            return;
        }

        if (llCloseRx() < 0)
        {
            printf("Error closing Rx connection\n");
            return;
        }

        double elapsedTime = getTimeInSeconds() - startTime;
        double bitrate = elapsedTime > 0.0 ? (totalBytesReceived * 8.0) / elapsedTime : 0.0;
        double efficiency = baudRate > 0 ? bitrate / baudRate : 0.0;

        printf("=========================================\n");
        printf("         APPLICATION PERFORMANCE (RX)     \n");
        printf("=========================================\n");
        printf("  Received Size      : %llu bytes\n", (unsigned long long)totalBytesReceived);
        printf("  Transfer Time      : %.3f seconds\n", elapsedTime);
        printf("  Throughput (R)     : %.2f bps\n", bitrate);
        printf("  Capacity (C)       : %d bps\n", baudRate);
        printf("  Efficiency (S=R/C) : %.4f (%.2f%%)\n", efficiency, efficiency * 100.0);
        printf("=========================================\n\n");
    }
    else
    {
        printf("Invalid role: %s. Must be 'tx' or 'rx'.\n", role);
    }
}
