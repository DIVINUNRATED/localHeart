#pragma once
#include <juce_core/juce_core.h>
#include <memory>

// Client WebSocket minimal (ws:// et wss://) qui s'appuie sur le système :
//  - macOS  : NSURLSessionWebSocketTask (TLS natif)
//  - Windows: WinHTTP WebSocket (TLS natif)
// Les callbacks du Listener sont appelés sur un thread réseau, jamais sur le thread message.
class WebSocketClient
{
public:
    struct Listener
    {
        virtual ~Listener() = default;
        virtual void wsOpened() = 0;
        virtual void wsClosed (const juce::String& reason) = 0;
        virtual void wsText (const juce::String& text) = 0;
        virtual void wsBinary (juce::MemoryBlock data) = 0;
    };

    virtual ~WebSocketClient() = default;

    /** Lance la connexion (asynchrone). Une instance ne sert qu'à une connexion. */
    virtual void connect (const juce::String& url) = 0;
    virtual void sendText (const juce::String& text) = 0;
    virtual void sendBinary (const void* data, size_t size) = 0;

    static std::unique_ptr<WebSocketClient> create (Listener& listener);
};
