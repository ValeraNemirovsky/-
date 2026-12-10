#ifndef HEADER_H
#define HEADER_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct Request {
    int id;
    std::string description;
    int arrival;
    int duration;
    bool urgent;
};

using Requests = std::vector<Request>;

class RequestQueue {
public:
    RequestQueue() = default;
    RequestQueue(const RequestQueue&) = delete;
    RequestQueue& operator=(const RequestQueue&) = delete;
    ~RequestQueue();

    void push(const Request& request);
    const Request* front() const;
    bool pop(Request& request);
    void printIds() const;

private:
    struct Node;

    // В пустой очереди оба указателя равны nullptr.
    Node* head_ = nullptr;
    Node* tail_ = nullptr;
};

class Simulation {
public:
    explicit Simulation(Requests& requests);
    bool finished() const;
    void step();
    void printStatus() const;
    void printReport() const;

private:
    using Time = std::int64_t;

    struct Result {
        Request request;
        Time start;
        Time finish;
    };

    static void printQueue(const char* label, const RequestQueue& queue);

    Requests future_;
    // Индекс первой заявки, которая ещё не поступила.
    std::size_t next_ = 0;
    Time time_ = 0;
    RequestQueue urgent_;
    RequestQueue regular_;
    Result active_{};
    bool busy_ = false;
    std::vector<Result> results_;
};

int runApplication();

#endif
