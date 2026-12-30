/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     OS desktop sidebar geometry and scrolling
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <libernt/osshelllayout.h>

int main(void)
{
    OSSHELL_RECT primary = {0, 0, 1024, 698}, work, sidebar;
    assert(OsShellSidebarLayout(&primary, 96, 1, 0, &work, &sidebar));
    assert(sidebar.left == 816 && sidebar.right == 1024);
    assert(sidebar.top == 0 && sidebar.bottom == 698);
    assert(work.right == sidebar.left && work.left == primary.left);
    assert(OsShellSidebarLayout(&primary, 96, 1, 1, &work, &sidebar));
    assert(sidebar.left == 0 && sidebar.right == 208 && work.left == sidebar.right);

    primary = (OSSHELL_RECT){-1440, -180, 0, 720};
    assert(OsShellSidebarLayout(&primary, 144, 1, 0, &work, &sidebar));
    assert(sidebar.left == -312 && sidebar.top == -180 && sidebar.bottom == 720);
    assert(work.right == -312 && work.left == -1440);

    primary = (OSSHELL_RECT){0, 0, 640, 410};
    assert(OsShellSidebarLayout(&primary, 96, 1, 0, &work, &sidebar));
    assert(work.right == 432);
    assert(!OsShellSidebarLayout(&primary, 144, 1, 0, &work, &sidebar));
    assert(work.right == 640 && sidebar.right == 0);
    assert(!OsShellSidebarLayout(&primary, 96, 0, 0, &work, &sidebar));
    assert(work.right == primary.right);
    assert(OsShellSidebarScroll(1000, 600, 400) == 200);
    assert(OsShellSidebarScroll(-10, 600, 400) == 0);
    assert(OsShellSidebarScroll(100, 400, 600) == 0);
    assert(OsShellSidebarScroll(80, 600, 400) == 80);
    OSSHELL_LAYOUT_STAMP Stamp = {0, 0, 0, 0};
    unsigned Updates = 0;
    for (unsigned i = 0; i < 1000; ++i)
        Updates += OsShellSidebarLayoutChanged(&Stamp, 208, 698, 0, 96);
    assert(Updates == 1);
    assert(OsShellSidebarLayoutChanged(&Stamp, 208, 698, 40, 96));
    assert(!OsShellSidebarLayoutChanged(&Stamp, 208, 698, 40, 96));
    assert(OsShellSidebarLayoutChanged(&Stamp, 208, 699, 40, 96));
    assert(OsShellSidebarLayoutChanged(&Stamp, 208, 699, 40, 144));
    assert(OsShellSidebarLayoutChanged(&Stamp, 312, 699, 40, 144));
    puts("OS shell sidebar geometry and scroll checks passed");
    return 0;
}
