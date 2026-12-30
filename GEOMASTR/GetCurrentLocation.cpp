#include <windows.h>
#include <wlanapi.h>
#include <winhttp.h>
#include <stdio.h>

#pragma comment(lib, "wlanapi.lib")
#pragma comment(lib, "winhttp.lib")

// Helper to send the JSON payload via WinHTTP POST
void PostGeolocationRequest(const wchar_t* apiKey, const char* jsonPayload) {
    HINTERNET hSession = WinHttpOpen(L"WinGeolocate/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return;

    HINTERNET hConnect = WinHttpConnect(hSession, L"www.googleapis.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return;
    }

    wchar_t path[256];
    swprintf_s(path, 256, L"/geolocation/v1/geolocate?key=%s", apiKey);

    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"POST", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (hRequest) {
        const wchar_t* headers = L"Content-Type: application/json\r\n";
        BOOL bResults = WinHttpSendRequest(
            hRequest,
            headers,
            (DWORD)-1L,
            (LPVOID)jsonPayload,
            (DWORD)strlen(jsonPayload),
            (DWORD)strlen(jsonPayload),
            0
        );

        if (bResults && WinHttpReceiveResponse(hRequest, NULL)) {
            DWORD dwSize = 0;
            DWORD dwDownloaded = 0;
            do {
                dwSize = 0;
                if (!WinHttpQueryDataAvailable(hRequest, &dwSize) || dwSize == 0) break;

                char* pszOutBuffer = (char*)calloc(dwSize + 1, 1);
                if (pszOutBuffer) {
                    if (WinHttpReadData(hRequest, (LPVOID)pszOutBuffer, dwSize, &dwDownloaded)) {
                        printf("%s", pszOutBuffer);
                    }
                    free(pszOutBuffer);
                }
            } while (dwSize > 0);
        }
        else {
            printf("HTTP request failed. Error: %lu\n", GetLastError());
        }
        WinHttpCloseHandle(hRequest);
    }
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
}

extern "C" int getCurrentLocation(void)
{
    const wchar_t* API_KEY = L"YOUR_API_KEY";
    HANDLE hClient = NULL;
    DWORD dwMaxClient = 2;
    DWORD dwCurVersion = 0;

    // 1. Open Native Wifi Handle
    if (WlanOpenHandle(dwMaxClient, NULL, &dwCurVersion, &hClient) != ERROR_SUCCESS) {
        printf("Failed to open WLAN handle.\n");
        return 1;
    }

    // 2. Enumerate Wireless Interfaces
    PWLAN_INTERFACE_INFO_LIST pIfList = NULL;
    if (WlanEnumInterfaces(hClient, NULL, &pIfList) != ERROR_SUCCESS || pIfList->dwNumberOfItems == 0) {
        printf("No Wi-Fi interfaces found. Falling back to IP-only lookup...\n");
        PostGeolocationRequest(API_KEY, "{\"considerIp\": true}");
        if (pIfList) WlanFreeMemory(pIfList);
        WlanCloseHandle(hClient, NULL);
        return 0;
    }

    // Use the first available Wi-Fi adapter
    GUID interfaceGuid = pIfList->InterfaceInfo[0].InterfaceGuid;

    // 3. Get visible Wi-Fi Access Points (BSS list)
    PWLAN_BSS_LIST pBssList = NULL;
    //DWORD st = WlanGetNetworkBssList(hClient, &interfaceGuid, NULL, dot11_BSS_type_infrastructure, FALSE, NULL, &pBssList);
    DWORD st = WlanGetNetworkBssList(hClient, &interfaceGuid, NULL, dot11_BSS_type_any, FALSE, NULL, &pBssList);
    if (st != ERROR_SUCCESS) {
        printf("Failed to retrieve BSS list.\n");
        WlanFreeMemory(pIfList);
        WlanCloseHandle(hClient, NULL);
        return 1;
    }

    // 4. Build JSON Payload
    char jsonPayload[16384] = "{\"considerIp\": true, \"wifiAccessPoints\": [";
    int validApCount = 0;

    for (DWORD i = 0; i < pBssList->dwNumberOfItems; i++) {
        WLAN_BSS_ENTRY entry = pBssList->wlanBssEntries[i];
        unsigned char* mac = entry.dot11Bssid;

        // Skip broadcast (FF:FF:FF:FF:FF:FF) or invalid MACs
        if (mac[0] == 0xFF && mac[1] == 0xFF && mac[2] == 0xFF) continue;

        char apJson[256];
        snprintf(apJson, sizeof(apJson),
            "%s{\"macAddress\": \"%02x:%02x:%02x:%02x:%02x:%02x\", \"signalStrength\": %ld}",
            (validApCount > 0 ? ", " : ""),
            mac[0], mac[1], mac[2], mac[3], mac[4], mac[5],
            entry.lRssi // Negative dBm value
        );

        if (strlen(jsonPayload) + strlen(apJson) + 10 < sizeof(jsonPayload)) {
            strcat_s(jsonPayload, sizeof(jsonPayload), apJson);
            validApCount++;
        }
    }
    strcat_s(jsonPayload, sizeof(jsonPayload), "]}");

    printf("Found %d Wi-Fi access points. Querying Google Geolocation API...\n\n", validApCount);

    // 5. Send request and print response
    PostGeolocationRequest(API_KEY, jsonPayload);
    printf("\n");

    // Cleanup
    WlanFreeMemory(pBssList);
    WlanFreeMemory(pIfList);
    WlanCloseHandle(hClient, NULL);
    return 0;
}
