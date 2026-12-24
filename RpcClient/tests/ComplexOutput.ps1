$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
$border = '  +------+----------------+----------+----------+'
for ($page = 1; $page -le 25; ++$page) {
    [Console]::WriteLine()
    [Console]::WriteLine(('  Inventory report {0:00}     Warehouse {1}  ' -f $page, [char](64 + $page)))
    [Console]::WriteLine($border)
    [Console]::WriteLine('  |   ID | Item           |    Units |    Value |')
    [Console]::WriteLine($border)
    for ($row = 1; $row -le 6; ++$row) {
        $id = ($page - 1) * 6 + $row
        $item = 'Part-{0:000}' -f $id
        [Console]::WriteLine(('  | {0,4} | {1,-14} | {2,8} | {3,8} |  ' -f $id, $item, ($id * 7), ($id * 121)))
    }
    [Console]::WriteLine($border)
    [Console]::WriteLine()
    [Console]::WriteLine(' ' * $page)
    [Console]::WriteLine(('    {0}     {1}     {2}  ' -f [char]0x4e2d, [char]0x6587, $page))
    [Console]::WriteLine('  Notes: ' + ('0123456789 ' * $page) + '   ')
    [Console]::WriteLine('    cd > "report.txt" & echo archived')
    [Console]::WriteLine(('    End of page {0,2}   ' -f $page))
    [Console]::WriteLine()
    [Console]::WriteLine()
}
