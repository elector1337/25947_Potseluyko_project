#pragma once

#include "finance.hpp"

#include <memory>

struct sqlite3;

namespace finance {

class SqliteExpenseRepository final : public ExpenseRepository {
public:
    explicit SqliteExpenseRepository(const std::string& path);

    ExpenseId add(const Expense& expense) override;
    std::optional<Entry> find(ExpenseId id) const override;
    std::vector<Entry> list(const Filter& filter) const override;
    bool update(const Entry& previous, const Expense& expense) override;
    bool remove(const Entry& previous) override;

private:
    struct CloseDatabase {
        void operator()(sqlite3* database) const;
    };

    std::unique_ptr<sqlite3, CloseDatabase> database_;
};

} // namespace finance
