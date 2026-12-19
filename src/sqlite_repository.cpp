#include "sqlite_repository.hpp"

#include <sqlite3.h>

#include <stdexcept>

namespace finance {
namespace {

[[noreturn]] void databaseError(sqlite3* database, std::string_view action) {
    const char* message = "SQLite не выделила память";
    if (database) {
        message = sqlite3_errmsg(database);
    }
    throw std::runtime_error(std::string(action) + ": " + message);
}

// владеет подготовленным запросом и освобождает его при выходе из области видимости
class Statement {
public:
    Statement(sqlite3* database, const std::string& sql) : database_(database) {
        if (sqlite3_prepare_v2(database_, sql.c_str(), -1, &statement_, nullptr) != SQLITE_OK) {
            databaseError(database_, "Не удалось подготовить запрос");
        }
    }

    ~Statement() { sqlite3_finalize(statement_); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    void bind(int index, std::int64_t value) {
        check(sqlite3_bind_int64(statement_, index, value));
    }

    void bind(int index, const std::string& value) {
        // просим SQLite скопировать текст, чтобы он оставался доступен запросу
        check(sqlite3_bind_text(statement_, index, value.c_str(), -1, SQLITE_TRANSIENT));
    }

    // возвращает true, пока запрос выдаёт строки, и false после завершения
    bool next() {
        const int result = sqlite3_step(statement_);
        if (result == SQLITE_ROW) {
            return true;
        }
        if (result != SQLITE_DONE) {
            databaseError(database_, "Ошибка выполнения запроса");
        }
        return false;
    }

    std::int64_t number(int column) const { return sqlite3_column_int64(statement_, column); }

    std::string text(int column) const {
        const auto* value = sqlite3_column_text(statement_, column);
        if (!value) {
            databaseError(database_, "Не удалось прочитать поле");
        }
        // копируем данные из буфера SQLite, пока запрос стоит на текущей строке
        return std::string(reinterpret_cast<const char*>(value), sqlite3_column_bytes(statement_, column));
    }

private:
    void check(int result) const {
        if (result != SQLITE_OK) {
            databaseError(database_, "Ошибка параметра запроса");
        }
    }

    sqlite3* database_;
    sqlite3_stmt* statement_ = nullptr;
};

void bindExpense(Statement& query, const Expense& expense) {
    // добавление и обновление используют один порядок первых четырёх параметров
    query.bind(1, expense.date().iso());
    query.bind(2, static_cast<int>(expense.category()));
    query.bind(3, expense.amount());
    query.bind(4, expense.note());
}

// читаем поля в порядке SELECT и восстанавливаем объект расхода
Entry readEntry(const Statement& query) {
    return {
        query.number(0),
        Expense(Date::parse(query.text(1)), categoryFromNumber(static_cast<int>(query.number(2))),
                query.number(3), query.text(4)),
        query.number(5)
    };
}

constexpr auto selectEntries = "SELECT id, spent_on, category, amount, note, version FROM expenses";

}

void SqliteExpenseRepository::CloseDatabase::operator()(sqlite3* database) const {
    sqlite3_close(database);
}

SqliteExpenseRepository::SqliteExpenseRepository(const std::string& path) {
    sqlite3* database = nullptr;
    const int result = sqlite3_open_v2(path.c_str(), &database,
                                      SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    // берём указатель под управление до обработки ошибки открытия
    database_.reset(database);
    if (result != SQLITE_OK) {
        databaseError(database, "Не удалось открыть базу");
    }
    // даём другой операции до двух секунд освободить заблокированную базу
    if (sqlite3_busy_timeout(database, 2000) != SQLITE_OK) {
        databaseError(database, "Не удалось настроить подключение");
    }

    Statement table(database, R"(
        CREATE TABLE IF NOT EXISTS expenses (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            spent_on TEXT NOT NULL CHECK (length(spent_on) = 10),
            category INTEGER NOT NULL CHECK (typeof(category) = 'integer' AND category BETWEEN 1 AND 8),
            amount INTEGER NOT NULL CHECK (typeof(amount) = 'integer' AND amount BETWEEN 1 AND 99999999999),
            note TEXT NOT NULL,
            version INTEGER NOT NULL DEFAULT 0 CHECK (typeof(version) = 'integer' AND version >= 0)
        )
    )");
    table.next();
    // индекс помогает выбирать записи за период и сортировать журнал
    Statement index(database, "CREATE INDEX IF NOT EXISTS expenses_by_date ON expenses(spent_on, id)");
    index.next();
}

ExpenseId SqliteExpenseRepository::add(const Expense& expense) {
    Statement query(database_.get(),
                    "INSERT INTO expenses(spent_on, category, amount, note) VALUES (?1, ?2, ?3, ?4)");
    bindExpense(query, expense);
    query.next();
    // возвращаем номер, который база присвоила новой записи
    return sqlite3_last_insert_rowid(database_.get());
}

std::optional<Entry> SqliteExpenseRepository::find(ExpenseId id) const {
    Statement query(database_.get(), std::string(selectEntries) + " WHERE id = ?1");
    query.bind(1, id);
    if (query.next()) {
        return readEntry(query);
    }
    // отсутствие строки по этому номеру представлено пустым optional
    return std::nullopt;
}

std::vector<Entry> SqliteExpenseRepository::list(const Filter& filter) const {
    // начальное условие позволяет добавлять каждый выбранный фильтр через AND
    std::string sql = std::string(selectEntries) + " WHERE 1 = 1";
    if (filter.from()) {
        sql += " AND spent_on >= ?1";
    }
    if (filter.to()) {
        sql += " AND spent_on <= ?2";
    }
    if (filter.category()) {
        sql += " AND category = ?3";
    }
    // среди расходов за один день первым показываем расход с большим номером
    sql += " ORDER BY spent_on DESC, id DESC";

    Statement query(database_.get(), sql);
    if (filter.from()) {
        query.bind(1, filter.from()->iso());
    }
    if (filter.to()) {
        query.bind(2, filter.to()->iso());
    }
    if (filter.category()) {
        query.bind(3, static_cast<int>(*filter.category()));
    }

    std::vector<Entry> entries;
    while (query.next()) {
        entries.push_back(readEntry(query));
    }
    return entries;
}

bool SqliteExpenseRepository::update(const Entry& previous, const Expense& expense) {
    // проверка версии защищает более свежие изменения от перезаписи
    Statement query(database_.get(), R"(
        UPDATE expenses
        SET spent_on = ?1, category = ?2, amount = ?3, note = ?4, version = version + 1
        WHERE id = ?5 AND version = ?6
    )");
    bindExpense(query, expense);
    query.bind(5, previous.id);
    query.bind(6, previous.version);
    query.next();
    // ноль изменённых строк означает, что номер или версия больше не совпадают
    return sqlite3_changes(database_.get()) == 1;
}

bool SqliteExpenseRepository::remove(const Entry& previous) {
    // удаляем только версию записи, которую показали перед подтверждением
    Statement query(database_.get(), "DELETE FROM expenses WHERE id = ?1 AND version = ?2");
    query.bind(1, previous.id);
    query.bind(2, previous.version);
    query.next();
    return sqlite3_changes(database_.get()) == 1;
}

}
