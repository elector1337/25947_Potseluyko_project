#!/bin/sh
set -eu

app=$1
temp_dir=$(mktemp -d "${TMPDIR:-/tmp}/finance-test.XXXXXX")
trap 'rm -rf "$temp_dir"' EXIT

expect() {
    if ! grep -Fq "$2" "$1"; then
        printf 'В выводе отсутствует строка: %s\n' "$2" >&2
        cat "$1" >&2
        exit 1
    fi
}

database="$temp_dir/test database.sqlite3"
output="$temp_dir/output.txt"

printf '1\n2026-02-29\n2026-11-10\n0\n12,34\n1\nЧай\n0\n' |
    "$app" --data "$database" > "$output"
expect "$output" 'Такой даты в календаре нет.'
expect "$output" 'Сумма должна быть больше нуля.'
expect "$output" 'Расход #1 добавлен.'

# снова запускаем программу с тем же файлом и проверяем сохранённый расход
printf '2\n2026-11-10\n2026-11-09\n2026-11-10\n1\n3\n1\n\n20,10\n\n-\n4\n1\nн\n0\n' |
    "$app" --data "$database" > "$output"
expect "$output" 'Начало периода должно быть раньше окончания'
expect "$output" '#1  2026-11-10  12,34 ₽'
expect "$output" 'Чай'
expect "$output" 'Расход #1 обновлён.'
expect "$output" 'Удаление отменено.'

printf '5\n\n\n\n4\n1\nд\n6\n\n\n\n0\n' | "$app" --data "$database" > "$output"
expect "$output" 'Итого: 20,10 ₽  ·  записей: 1'
expect "$output" 'Расход #1 удалён.'
expect "$output" 'Итого: 0,00 ₽  ·  записей: 0'

printf '2\n\n\n\n0\n' | "$app" --data "$database" > "$output"
expect "$output" 'Расходов по заданным условиям нет.'

# сверяем итоги обоих отчётов на готовых демонстрационных данных
printf '5\n\n\n\n6\n\n\n\n0\n' | "$app" --demo > "$output"
expect "$output" 'Итого: 53 352,00 ₽  ·  записей: 11'
expect "$output" 'Жильё  ·  37 000,00 ₽'
expect "$output" '2026-10  ·  23 786,00 ₽'
expect "$output" '2026-11  ·  29 566,00 ₽'

printf 'Консольные сценарии, перезапуск и демонстрационная база проверены.\n'
