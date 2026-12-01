#include "WebSocketClient.h"

#ifndef WIN32_LEAN_AND_MEAN
 #define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>

#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

namespace
{
    class WinWebSocketClient final : public WebSocketClient
    {
    public:
        explicit WinWebSocketClient (Listener& l) : listener (&l) {}

        ~WinWebSocketClient() override
        {
            {
                std::lock_guard<std::mutex> g (listenerLock);
                listener = nullptr;
            }

            stopping = true;

            {
                std::lock_guard<std::mutex> g (handleLock);
                if (hWebSocket != nullptr)
                    WinHttpWebSocketClose (hWebSocket, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, nullptr, 0);
                // Fermer la session débloque un WinHttpWebSocketReceive en attente.
                if (hSession != nullptr) { WinHttpCloseHandle (hSession); hSession = nullptr; }
            }

            if (worker.joinable())
                worker.join();

            std::lock_guard<std::mutex> g (handleLock);
            if (hWebSocket != nullptr) { WinHttpCloseHandle (hWebSocket); hWebSocket = nullptr; }
            if (hConnect != nullptr)   { WinHttpCloseHandle (hConnect);   hConnect = nullptr; }
        }

        void connect (const juce::String& url) override
        {
            worker = std::thread ([this, url] { run (url); });
        }

        void sendText (const juce::String& text) override
        {
            auto utf8 = text.toUTF8();
            send (WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, utf8.getAddress(), (DWORD) utf8.sizeInBytes() - 1);
        }

        void sendBinary (const void* data, size_t size) override
        {
            send (WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE, data, (DWORD) size);
        }

    private:
        template <typename Fn>
        void notify (Fn&& fn)
        {
            std::lock_guard<std::mutex> g (listenerLock);
            if (listener != nullptr)
                fn (*listener);
        }

        void reportClosed (const juce::String& why)
        {
            if (closedReported.exchange (true)) return;
            notify ([&] (Listener& l) { l.wsClosed (why); });
        }

        void send (WINHTTP_WEB_SOCKET_BUFFER_TYPE type, const void* data, DWORD size)
        {
            std::lock_guard<std::mutex> g (sendLock);
            HINTERNET ws;
            {
                std::lock_guard<std::mutex> h (handleLock);
                ws = hWebSocket;
            }
            if (ws == nullptr || stopping) return;
            WinHttpWebSocketSend (ws, type, (PVOID) data, size);
        }

        static juce::String errorText (const juce::String& where)
        {
            return where + " (erreur " + juce::String ((int) GetLastError()) + ")";
        }

        void run (juce::String url)
        {
            // Découpe de l'adresse : ws(s)://hote[:port][/chemin]
            bool secure = url.startsWithIgnoreCase ("wss://") || url.startsWithIgnoreCase ("https://");
            juce::String rest = url.fromFirstOccurrenceOf ("://", false, false);
            if (rest.isEmpty()) rest = url;
            juce::String hostPort = rest.upToFirstOccurrenceOf ("/", false, false);
            juce::String path = rest.fromFirstOccurrenceOf ("/", true, false);
            if (path.isEmpty()) path = "/";
            juce::String host = hostPort;
            INTERNET_PORT port = secure ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT;
            if (hostPort.containsChar (':'))
            {
                host = hostPort.upToLastOccurrenceOf (":", false, false);
                port = (INTERNET_PORT) hostPort.fromLastOccurrenceOf (":", false, false).getIntValue();
            }

            {
                std::lock_guard<std::mutex> g (handleLock);
                hSession = WinHttpOpen (L"localHeart/0.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
                if (hSession == nullptr) { reportClosed (errorText ("WinHttpOpen")); return; }
                hConnect = WinHttpConnect (hSession, host.toWideCharPointer(), port, 0);
            }
            if (hConnect == nullptr) { reportClosed (errorText ("connexion impossible")); return; }

            HINTERNET hRequest = WinHttpOpenRequest (hConnect, L"GET", path.toWideCharPointer(), nullptr,
                                                     WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                     secure ? WINHTTP_FLAG_SECURE : 0);
            if (hRequest == nullptr) { reportClosed (errorText (juce::String::fromUTF8 ("requête impossible"))); return; }

            WinHttpSetTimeouts (hRequest, 15000, 15000, 15000, 15000);

            if (! WinHttpSetOption (hRequest, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0)
                || ! WinHttpSendRequest (hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0)
                || ! WinHttpReceiveResponse (hRequest, nullptr))
            {
                reportClosed (errorText ("serveur injoignable"));
                WinHttpCloseHandle (hRequest);
                return;
            }

            DWORD status = 0, statusSize = sizeof (status);
            WinHttpQueryHeaders (hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
            if (status != 101)
            {
                reportClosed (juce::String::fromUTF8 ("le serveur a refusé (HTTP ") + juce::String ((int) status) + ")");
                WinHttpCloseHandle (hRequest);
                return;
            }

            HINTERNET ws = WinHttpWebSocketCompleteUpgrade (hRequest, 0);
            WinHttpCloseHandle (hRequest);
            if (ws == nullptr) { reportClosed (errorText ("upgrade WebSocket")); return; }

            // Pas de timeout de réception : la connexion reste ouverte (le serveur envoie des pings).
            DWORD zero = 0;
            WinHttpSetOption (ws, WINHTTP_OPTION_RECEIVE_TIMEOUT, &zero, sizeof (zero));

            {
                std::lock_guard<std::mutex> g (handleLock);
                hWebSocket = ws;
            }

            notify ([] (Listener& l) { l.wsOpened(); });

            std::vector<char> message;
            std::vector<char> buffer (64 * 1024);

            while (! stopping)
            {
                DWORD read = 0;
                WINHTTP_WEB_SOCKET_BUFFER_TYPE type;
                DWORD err = WinHttpWebSocketReceive (ws, buffer.data(), (DWORD) buffer.size(), &read, &type);
                if (err != NO_ERROR)
                {
                    reportClosed ("connexion perdue (erreur " + juce::String ((int) err) + ")");
                    break;
                }

                if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE)
                {
                    reportClosed (juce::String::fromUTF8 ("fermé par le serveur"));
                    break;
                }

                message.insert (message.end(), buffer.begin(), buffer.begin() + read);

                if (type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE)
                {
                    juce::String text = juce::String::fromUTF8 (message.data(), (int) message.size());
                    message.clear();
                    notify ([&] (Listener& l) { l.wsText (text); });
                }
                else if (type == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE)
                {
                    juce::MemoryBlock mb (message.data(), message.size());
                    message.clear();
                    notify ([&] (Listener& l) { l.wsBinary (std::move (mb)); });
                }
                // *_FRAGMENT_BUFFER_TYPE : on continue d'accumuler
            }

            if (stopping)
                reportClosed (juce::String::fromUTF8 ("déconnecté"));
        }

        std::mutex listenerLock, handleLock, sendLock;
        Listener* listener;
        std::atomic<bool> stopping { false }, closedReported { false };
        HINTERNET hSession = nullptr, hConnect = nullptr, hWebSocket = nullptr;
        std::thread worker;
    };
}

std::unique_ptr<WebSocketClient> WebSocketClient::create (Listener& l)
{
    return std::make_unique<WinWebSocketClient> (l);
}
