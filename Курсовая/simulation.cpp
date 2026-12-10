#include "header.h"

#include <algorithm>
#include <iomanip>
#include <iostream>

struct RequestQueue::Node {
    Request request;
    Node* next;
};

RequestQueue::~RequestQueue() {
    while (head_) {
        Node* node = head_;
        head_ = node->next;
        delete node;
    }
}

void RequestQueue::push(const Request& request) {
    Node* node = new Node{request, nullptr};
    if (tail_) {
        tail_->next = node;
    } else {
        head_ = node;
    }
    tail_ = node;
}

const Request* RequestQueue::front() const {
    return head_ ? &head_->request : nullptr;
}

bool RequestQueue::pop(Request& request) {
    if (!head_) {
        return false;
    }
    Node* node = head_;
    request = node->request;
    head_ = node->next;
    delete node;
    if (!head_) {
        tail_ = nullptr;
    }
    return true;
}

void RequestQueue::printIds() const {
    for (const Node* node = head_; node; node = node->next) {
        std::cout << " #" << node->request.id;
    }
}

Simulation::Simulation(Requests& requests) {
    future_.swap(requests);
    // Стабильная сортировка сохраняет порядок ввода заявок, пришедших в один такт.
    std::stable_sort(future_.begin(), future_.end(),
                     [](const Request& first, const Request& second) {
                         return first.arrival < second.arrival;
                     });
    results_.reserve(future_.size());
}

bool Simulation::finished() const {
    return results_.size() == future_.size();
}

void Simulation::step() {
    // Завершение и поступление могут совпасть по времени. Принимаем все новые
    // заявки до выбора следующей, чтобы срочная могла начаться в тот же такт.
    if (busy_ && active_.finish == time_) {
        results_.push_back(active_);
        busy_ = false;
    }

    while (next_ < future_.size() && future_[next_].arrival == time_) {
        const Request& request = future_[next_++];
        auto& queue = request.urgent ? urgent_ : regular_;
        queue.push(request);
    }

    // Срочная заявка ждёт в очереди, пока исполнитель занят.
    if (!busy_) {
        auto& queue = urgent_.front() ? urgent_ : regular_;
        if (queue.pop(active_.request)) {
            active_.start = time_;
            active_.finish = time_ + active_.request.duration;
            busy_ = true;
        }
    }

    printStatus();
    ++time_;
}

void Simulation::printStatus() const {
    std::cout << "\nВремя: " << time_ << '\n';
    printQueue("Срочная очередь", urgent_);
    printQueue("Обычная очередь", regular_);
    if (busy_) {
        const auto& job = active_;
        std::cout << "В обработке: #" << job.request.id << " — "
                  << job.request.description << " ("
                  << (job.request.urgent ? "срочная" : "обычная")
                  << ", начало " << job.start << ", завершение " << job.finish
                  << ", осталось " << job.finish - time_ << ")\n";
    } else {
        std::cout << "Исполнитель свободен.\n";
    }
}

void Simulation::printReport() const {
    std::cout << "\nИтоговый отчёт\n";
    if (results_.empty()) {
        std::cout << "Заявок нет.\n";
        return;
    }

    std::cout << "ID | Поступление | Начало | Завершение | Ожидание | Описание\n";
    long double totalWait = 0;
    Time maxWait = 0;
    for (const auto& result : results_) {
        const Time wait = result.start - result.request.arrival;
        totalWait += wait;
        maxWait = std::max(maxWait, wait);
        std::cout << result.request.id << " | " << result.request.arrival << " | "
                  << result.start << " | " << result.finish << " | " << wait
                  << " | " << result.request.description << '\n';
    }
    std::cout << "Среднее время ожидания: " << std::fixed << std::setprecision(2)
              << totalWait / results_.size() << '\n'
              << "Максимальное время ожидания: " << maxWait << '\n';
}

void Simulation::printQueue(const char* label, const RequestQueue& queue) {
    std::cout << label << ':';
    if (!queue.front()) {
        std::cout << " пуста";
    }
    queue.printIds();
    std::cout << '\n';
}
