#include "WebSocketClient.h"
#import <Foundation/Foundation.h>
#include <mutex>

namespace
{
    // État partagé entre l'objet C++ et les blocs Objective-C : permet de couper
    // proprement les callbacks quand le client est détruit.
    struct Shared
    {
        std::mutex lock;
        WebSocketClient::Listener* listener = nullptr;
        bool closedReported = false;

        template <typename Fn>
        void call (Fn&& fn)
        {
            std::lock_guard<std::mutex> g (lock);
            if (listener != nullptr)
                fn (*listener);
        }

        void reportClosed (const juce::String& reason)
        {
            std::lock_guard<std::mutex> g (lock);
            if (listener != nullptr && ! closedReported)
            {
                closedReported = true;
                listener->wsClosed (reason);
            }
        }
    };
}

@interface LHWebSocketDelegate : NSObject <NSURLSessionWebSocketDelegate>
{
@public
    std::shared_ptr<Shared> shared;
}
@end

@implementation LHWebSocketDelegate
- (void) URLSession: (NSURLSession*) session
      webSocketTask: (NSURLSessionWebSocketTask*) task
didOpenWithProtocol: (NSString*) protocol
{
    juce::ignoreUnused (session, task, protocol);
    auto sh = shared;
    sh->call ([] (WebSocketClient::Listener& l) { l.wsOpened(); });
}

- (void) URLSession: (NSURLSession*) session
      webSocketTask: (NSURLSessionWebSocketTask*) task
   didCloseWithCode: (NSURLSessionWebSocketCloseCode) code
             reason: (NSData*) reason
{
    juce::ignoreUnused (session, task, reason);
    shared->reportClosed (juce::String::fromUTF8 ("fermé (code ") + juce::String ((int) code) + ")");
}

- (void) URLSession: (NSURLSession*) session
               task: (NSURLSessionTask*) task
didCompleteWithError: (NSError*) error
{
    juce::ignoreUnused (session, task);
    juce::String why = error != nil ? juce::String::fromUTF8 ([[error localizedDescription] UTF8String])
                                    : juce::String::fromUTF8 ("connexion terminée");
    shared->reportClosed (why);
}
@end

namespace
{
    void receiveLoop (NSURLSessionWebSocketTask* task, std::shared_ptr<Shared> sh)
    {
        [task receiveMessageWithCompletionHandler: ^(NSURLSessionWebSocketMessage* msg, NSError* err)
        {
            if (err != nil || msg == nil)
            {
                sh->reportClosed (err != nil ? juce::String::fromUTF8 ([[err localizedDescription] UTF8String])
                                             : juce::String ("message vide"));
                return;
            }

            if (msg.type == NSURLSessionWebSocketMessageTypeString)
            {
                juce::String text = juce::String::fromUTF8 ([msg.string UTF8String]);
                sh->call ([&] (WebSocketClient::Listener& l) { l.wsText (text); });
            }
            else
            {
                NSData* d = msg.data;
                juce::MemoryBlock mb ([d bytes], (size_t) [d length]);
                sh->call ([&] (WebSocketClient::Listener& l) { l.wsBinary (std::move (mb)); });
            }

            receiveLoop (task, sh);
        }];
    }

    class MacWebSocketClient final : public WebSocketClient
    {
    public:
        explicit MacWebSocketClient (Listener& l)
        {
            shared = std::make_shared<Shared>();
            shared->listener = &l;
        }

        ~MacWebSocketClient() override
        {
            {
                std::lock_guard<std::mutex> g (shared->lock);
                shared->listener = nullptr;
            }

            if (task != nil)
            {
                [task cancelWithCloseCode: NSURLSessionWebSocketCloseCodeNormalClosure reason: nil];
                [task release];
                task = nil;
            }

            if (session != nil)
            {
                [session invalidateAndCancel];
                [session release];
                session = nil;
            }

            if (delegate != nil)
            {
                [delegate release];
                delegate = nil;
            }
        }

        void connect (const juce::String& urlString) override
        {
            NSURL* url = [NSURL URLWithString: [NSString stringWithUTF8String: urlString.toRawUTF8()]];
            if (url == nil)
            {
                shared->reportClosed ("adresse invalide");
                return;
            }

            delegate = [[LHWebSocketDelegate alloc] init];
            delegate->shared = shared;

            NSURLSessionConfiguration* cfg = [NSURLSessionConfiguration ephemeralSessionConfiguration];
            cfg.timeoutIntervalForRequest = 15;
            cfg.timeoutIntervalForResource = 60 * 60 * 24 * 7;

            NSOperationQueue* queue = [[[NSOperationQueue alloc] init] autorelease];
            queue.maxConcurrentOperationCount = 1;

            session = [[NSURLSession sessionWithConfiguration: cfg delegate: delegate delegateQueue: queue] retain];
            task = [[session webSocketTaskWithURL: url] retain];
            task.maximumMessageSize = 128 * 1024 * 1024;
            [task resume];
            receiveLoop (task, shared);
        }

        void sendText (const juce::String& text) override
        {
            if (task == nil) return;
            NSURLSessionWebSocketMessage* m = [[NSURLSessionWebSocketMessage alloc]
                                                 initWithString: [NSString stringWithUTF8String: text.toRawUTF8()]];
            [task sendMessage: m completionHandler: ^(NSError*) {}];
            [m release];
        }

        void sendBinary (const void* data, size_t size) override
        {
            if (task == nil) return;
            NSData* d = [NSData dataWithBytes: data length: size];
            NSURLSessionWebSocketMessage* m = [[NSURLSessionWebSocketMessage alloc] initWithData: d];
            [task sendMessage: m completionHandler: ^(NSError*) {}];
            [m release];
        }

    private:
        std::shared_ptr<Shared> shared;
        LHWebSocketDelegate* delegate = nil;
        NSURLSession* session = nil;
        NSURLSessionWebSocketTask* task = nil;
    };
}

std::unique_ptr<WebSocketClient> WebSocketClient::create (Listener& l)
{
    return std::make_unique<MacWebSocketClient> (l);
}
