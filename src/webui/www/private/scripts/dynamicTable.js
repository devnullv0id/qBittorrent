/*
 * MIT License
 * Copyright (c) 2008 Ishan Arora <ishan@qbittorrent.org> & Christophe Dumez <chris@qbittorrent.org>
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

/**************************************************************

    Script      : Dynamic Table
    Version     : 0.5
    Authors     : Ishan Arora & Christophe Dumez
    Desc        : Programmable sortable table
    Licence     : Open Source MIT Licence

 **************************************************************/

"use strict";

window.qBittorrent ??= {};
window.qBittorrent.DynamicTable ??= (() => {
    const exports = () => {
        return {
            TorrentsTable: TorrentsTable,
            TorrentPeersTable: TorrentPeersTable,
            SearchResultsTable: SearchResultsTable,
            SearchPluginsTable: SearchPluginsTable,
            TorrentTrackersTable: TorrentTrackersTable,
            TorrentFilesTable: TorrentFilesTable,
            BulkRenameTorrentFilesTable: BulkRenameTorrentFilesTable,
            AddTorrentFilesTable: AddTorrentFilesTable,
            LogMessageTable: LogMessageTable,
            LogPeerTable: LogPeerTable,
            RssFeedTable: RssFeedTable,
            RssArticleTable: RssArticleTable,
            RssDownloaderRulesTable: RssDownloaderRulesTable,
            RssDownloaderFeedSelectionTable: RssDownloaderFeedSelectionTable,
            RssDownloaderArticlesTable: RssDownloaderArticlesTable,
            TorrentWebseedsTable: TorrentWebseedsTable,
            TorrentCreationTasksTable: TorrentCreationTasksTable,
        };
    };

    const compareNumbers = (val1, val2) => {
        if (val1 < val2)
            return -1;
        if (val1 > val2)
            return 1;
        return 0;
    };

    // replacing a cell's text node relayouts the row, even with the same text
    const setCellText = (element, text) => {
        const value = `${text ?? ""}`;
        const node = element.firstChild;
        if ((node !== null) && (node === element.lastChild) && (node.nodeType === Node.TEXT_NODE) && (node.data === value))
            return;
        element.textContent = value;
    };

    const toDateString = (value) => {
        return (value > 0) ? window.qBittorrent.Misc.formatDate(new Date(value * 1000)) : "";
    };

    const localPreferences = new window.qBittorrent.LocalPreferences.LocalPreferences();
    const clientData = window.qBittorrent.ClientData ?? window.parent.qBittorrent.ClientData;
    const screenQueries = window.parent.qBittorrent.Screen.queries;

    class DynamicTable {
        #DynamicTableHeaderContextMenuClass = null;
        skipsUnchangedRows = false;
        serverSideList = false;

        get rowHeight() {
            return screenQueries.coarse.matches ? 44 : this.densityRowHeight;
        }

        // the part of the list that is in view
        get viewOffset() {
            return this.dynamicTableDiv.scrollTop;
        }

        get viewHeight() {
            return this.dynamicTableDiv.offsetHeight;
        }

        setup(dynamicTableDivId, dynamicTableFixedHeaderDivId, contextMenu) {
            this.dynamicTableDivId = dynamicTableDivId;
            this.dynamicTableFixedHeaderDivId = dynamicTableFixedHeaderDivId;
            this.dynamicTableDiv = document.getElementById(dynamicTableDivId);
            this.fixedTableHeader = document.querySelector(`#${dynamicTableFixedHeaderDivId} thead tr`);
            // the body table is the direct child; the fixed header table is nested in a child div
            this.table = this.dynamicTableDiv.querySelector(":scope > table");
            this.colgroup = document.createElement("colgroup");
            this.table.prepend(this.colgroup);
            // the fixed header table needs its own colgroup so its columns size identically to the body
            this.fixedTableHeaderColgroup = document.createElement("colgroup");
            this.fixedTableHeader.closest("table").prepend(this.fixedTableHeaderColgroup);
            this.tableBody = this.table.querySelector("tbody");
            this.densityRowHeight = (clientData.get("display_density") === "compact") ? 22 : 26;
            this.rows = new Map();
            this.rowVersion = 0;
            this.renderedRows = [];
            this.sortedRows = [];
            this.sortCall = 0;
            this.cachedElements = [];
            this.selectedRows = [];
            this.hasStandInFocus = false;
            this.columns = [];
            this.contextMenu = contextMenu;
            this.sortedColumn = localPreferences.get(`sorted_column_${this.dynamicTableDivId}`, 0);
            this.reverseSort = localPreferences.get(`reverse_sort_${this.dynamicTableDivId}`, "0");
            this.secondarySortedColumn = localPreferences.get(`secondary_sorted_column_${this.dynamicTableDivId}`) || null;
            this.secondaryReverseSort = localPreferences.get(`secondary_reverse_sort_${this.dynamicTableDivId}`, "0");
            this.initColumns();
            this.loadColumnsOrder();
            this.updateTableHeaders();
            this.setupCommonEvents();
            this.setupHeaderEvents();
            this.setupHeaderMenu();
            this.setupAltRow();
            this.setupVirtualList();
        }

        setupVirtualList() {
            this.table.style.position = "relative";

            this.renderedOffset = this.viewOffset;
            this.renderedHeight = this.viewHeight;
            this.renderedRowHeight = this.rowHeight;
            const resizeCallback = window.qBittorrent.Misc.createDebounceHandler(100, () => {
                if (!this.dynamicTableDiv.isConnected) {
                    resizeObserver.disconnect();
                    return;
                }

                const height = this.viewHeight;
                const needRerender = (this.renderedHeight < height);
                this.renderedHeight = height;
                if (this.renderedRowHeight !== this.rowHeight)
                    this.changeRowHeight();
                else if (needRerender)
                    this.rerender();
            });
            const resizeObserver = new ResizeObserver(resizeCallback);
            resizeObserver.observe(this.dynamicTableDiv);
        }

        changeRowHeight() {
            if (this.renderedHeight === 0)
                return;

            // keep the first row in view where it is
            this.renderedOffset = Math.round((this.renderedOffset / this.renderedRowHeight) * this.rowHeight);
            this.rerender();
            this.dynamicTableDiv.scrollTop = this.renderedOffset;
            this.renderScrolledRows();
        }

        renderScrolledRows() {
            const offset = this.viewOffset;
            if (offset !== this.renderedOffset) {
                this.renderedOffset = offset;
                this.rerender(this.renderedRows, true);
            }
        }

        setupCommonEvents() {
            this.dynamicTableDiv.addEventListener("scroll", (e) => { this.renderScrolledRows(); });

            this.dynamicTableDiv.addEventListener("click", (e) => {
                // a card's checkbox selects by itself
                if (e.target.closest(".cardCheckbox") !== null)
                    return;

                const tr = e.target.closest("tr");
                if ((tr === null) || (tr.rowId === undefined)) {
                    // clicking on the table body deselects all rows
                    this.deselectAll();
                    this.setRowClass();
                    return;
                }

                if (e.ctrlKey || e.metaKey) {
                    // CTRL/CMD ⌘ key was pressed
                    if (this.isRowSelected(tr.rowId))
                        this.deselectRow(tr.rowId);
                    else
                        this.selectRow(tr.rowId);
                }
                else if (e.shiftKey && (this.selectedRows.length === 1)) {
                    // Shift key was pressed
                    this.selectRows(this.getSelectedRowId(), tr.rowId);
                }
                else {
                    // Simple selection
                    this.deselectAll();
                    this.selectRow(tr.rowId);
                }

                // WebKit starts Shift+Tab at the clicked cell, and would stay on this row
                if (document.activeElement === tr) {
                    tr.blur();
                    tr.focus({ preventScroll: true });
                }
            });

            this.dynamicTableDiv.addEventListener("contextmenu", (e) => {
                const tr = e.target.closest("tr");
                // the header row is no row to select
                if ((tr === null) || (tr.rowId === undefined))
                    return;

                if (!this.isRowSelected(tr.rowId)) {
                    this.deselectAll();
                    this.selectRow(tr.rowId);
                }
            }, true);

            // the rows are the list's Tab stop, not the box that scrolls them
            this.dynamicTableDiv.tabIndex = -1;
            this.dynamicTableDiv.addEventListener("focusin", (e) => {
                this.hasStandInFocus = false;
                const tr = e.target.closest("tr");
                if (tr?.rowId === undefined)
                    return;

                this.focusedRowId = tr.rowId;
                this.updateTabStop();
            });

            this.dynamicTableDiv.addEventListener("keydown", (e) => {
                let tr = e.target.closest("tr");
                if (!tr)
                    return;

                // the list may have scrolled on since it gave this row the focus
                if (this.hasStandInFocus) {
                    const inView = Array.prototype.filter.call(this.getTrs(), ({ renderedTop }) => (renderedTop >= this.renderedOffset) && (renderedTop <= (this.renderedOffset + this.renderedHeight - this.rowHeight)));
                    if (!inView.includes(tr)) {
                        tr = inView.find(row => (row.rowId === this.getSelectedRowId())) ?? inView[0] ?? tr;
                        tr.focus({ preventScroll: true });
                    }
                }

                switch (e.key) {
                    case "ArrowUp":
                    case "ArrowDown": {
                        e.preventDefault();
                        const visibleRows = Array.prototype.filter.call(this.getTrs(), (row => !row.classList.contains("invisible") && (row.style.display !== "none")));
                        const next = visibleRows[visibleRows.indexOf(tr) + ((e.key === "ArrowDown") ? 1 : -1)];
                        if (next === undefined)
                            break;

                        if (e.shiftKey) {
                            const anchor = this.isRowSelected(this.selectionAnchorId) ? this.selectionAnchorId : tr.rowId;
                            this.selectRows(anchor, next.rowId);
                            this.selectionAnchorId = anchor;
                        }
                        else if (!e.ctrlKey && !e.metaKey) {
                            this.deselectAll();
                            this.selectRow(next.rowId);
                            this.selectionAnchorId = next.rowId;
                        }
                        next.focus({ preventScroll: true });
                        const headerHeight = this.dynamicTableDiv.querySelector(":scope > .dynamicTableFixedHeaderDiv")?.offsetHeight ?? 0;
                        this.dynamicTableDiv.style.scrollPaddingTop = `${headerHeight}px`;
                        next.scrollIntoView({ block: "nearest" });
                        break;
                    }

                    case " ":
                        if (e.target.rowId === undefined)
                            break;

                        e.preventDefault();
                        if (this.isRowSelected(tr.rowId))
                            this.deselectRow(tr.rowId);
                        else
                            this.selectRow(tr.rowId);
                        this.selectionAnchorId = tr.rowId;
                        break;
                }
            });
        }

        setupHeaderEvents() {
            this.currentHeaderAction = "";
            this.canResize = false;

            const resetElementBorderStyle = (el, side = "both") => {
                if ((side === "left") || (side === "both"))
                    el.style.borderLeft = "";
                if ((side === "right") || (side === "both"))
                    el.style.borderRight = "";
            };

            const mouseMoveFn = function(e) {
                const brect = e.target.getBoundingClientRect();
                const mouseXRelative = e.clientX - brect.left;
                if (this.currentHeaderAction === "") {
                    let previousTh = e.target.previousElementSibling;
                    while ((previousTh !== null) && previousTh.classList.contains("invisible"))
                        previousTh = previousTh.previousElementSibling;

                    if ((brect.width - mouseXRelative) < 5) {
                        this.resizeTh = e.target;
                        this.canResize = true;
                        e.target.closest("tr").style.cursor = "col-resize";
                    }
                    else if ((mouseXRelative < 5) && (previousTh !== null)) {
                        this.resizeTh = previousTh;
                        this.canResize = true;
                        e.target.closest("tr").style.cursor = "col-resize";
                    }
                    else {
                        this.canResize = false;
                        e.target.closest("tr").style.cursor = "";
                    }
                }
                if (this.currentHeaderAction === "drag") {
                    this.dropSide = (mouseXRelative > (brect.width / 2)) ? "right" : "left";

                    e.target.closest("tr").style.cursor = "move";

                    const borderStyle = "solid var(--color-warning)";
                    if (this.dropSide === "left") {
                        e.target.style.borderLeft = borderStyle;
                        e.target.style.borderLeftWidth = "initial";
                    }
                    else {
                        e.target.style.borderRight = borderStyle;
                        e.target.style.borderRightWidth = "initial";
                    }

                    resetElementBorderStyle(e.target, ((this.dropSide === "right") ? "left" : "right"));
                }
                this.lastHoverTh = e.target;
                this.lastClientX = e.clientX;
            }.bind(this);

            const mouseOutFn = (e) => {
                resetElementBorderStyle(e.target);
            };

            const onBeforeStart = function(el) {
                this.clickedTh = el;
                this.currentHeaderAction = "start";
                this.dragMovement = false;
                this.dragStartX = this.lastClientX;
            }.bind(this);

            const onStart = function(el, event) {
                if (this.canResize) {
                    this.currentHeaderAction = "resize";
                    this.startWidth = Number.parseInt(this.resizeTh.style.width, 10);
                }
                else {
                    this.currentHeaderAction = "drag";
                    el.style.backgroundColor = "var(--color-surface-accent)";
                }
            }.bind(this);

            const onDrag = function(event) {
                if (this.currentHeaderAction === "resize") {
                    let width = this.startWidth + (event.pageX - this.dragStartX);
                    if (width < 16)
                        width = 16;

                    this.#setColumnWidth(this.resizeTh.columnName, width);
                }
            }.bind(this);

            const onComplete = function(el, event) {
                resetElementBorderStyle(this.lastHoverTh);
                el.style.backgroundColor = "";
                if (this.currentHeaderAction === "resize")
                    this.saveColumnWidth(this.resizeTh.columnName);
                if ((this.currentHeaderAction === "drag") && (el !== this.lastHoverTh)) {
                    this.saveColumnsOrder();
                    const val = localPreferences.get(`columns_order_${this.dynamicTableDivId}`).split(",").filter((name) => name !== el.columnName);
                    let pos = val.indexOf(this.lastHoverTh.columnName);
                    if (this.dropSide === "right")
                        ++pos;
                    val.splice(pos, 0, el.columnName);
                    localPreferences.set(`columns_order_${this.dynamicTableDivId}`, val.join(","));
                    const oldIndexByName = new Map(this.columnsWithCells().map((col, i) => [col.name, i]));
                    this.loadColumnsOrder();
                    this.updateTableHeaders();
                    for (const tr of this.cachedElements) {
                        if (!tr)
                            continue;
                        const tds = [...tr.children];
                        tr.replaceChildren(...this.columnsWithCells().map(col => tds[oldIndexByName.get(col.name)]));
                    }
                    this.tableBody.replaceChildren();
                    this.rerender();
                    this.reselectRows(this.selectedRowsIds());
                }
                if (this.currentHeaderAction === "drag") {
                    resetElementBorderStyle(el);
                    for (const e of el.parentElement.children) {
                        if ((e !== el) && (e.classList.length === 0))
                            resetElementBorderStyle(e);
                    }
                }
                this.currentHeaderAction = "";
            }.bind(this);

            const onCancel = function(el) {
                this.currentHeaderAction = "";

                // ignore click/touch events performed when on the column's resize area
                if (!this.canResize)
                    this.setSortedColumn(el.columnName);
            }.bind(this);

            const onMouseDown = (event) => {
                if (event.button === 2)
                    return;

                const th = event.currentTarget;
                const listeners = new AbortController();
                let isDragging = false;

                event.preventDefault();
                onBeforeStart(th);
                document.addEventListener("mousemove", (e) => {
                    if (isDragging) {
                        onDrag(e);
                    }
                    else if (Math.hypot((e.pageX - event.pageX), (e.pageY - event.pageY)) > 6) {
                        isDragging = true;
                        onStart(th);
                    }
                }, { signal: listeners.signal });
                document.addEventListener("mouseup", (e) => {
                    listeners.abort();
                    if (isDragging)
                        onComplete(th);
                    else
                        onCancel(th);
                }, { signal: listeners.signal });
            };

            const onDoubleClick = function(e) {
                e.preventDefault();
                this.currentHeaderAction = "";

                // only resize when hovering on the column's resize area
                if (this.canResize) {
                    this.currentHeaderAction = "resize";
                    this.autoResizeColumn(this.resizeTh.columnName);
                    onComplete(e.target);
                }
            }.bind(this);

            for (const th of this.getRowCells(this.fixedTableHeader)) {
                th.addEventListener("mousemove", (event) => mouseMoveFn(event));
                th.addEventListener("mouseout", (event) => mouseOutFn(event));
                th.addEventListener("mousedown", (event) => onMouseDown(event));
                th.addEventListener("dblclick", (event) => onDoubleClick(event));
            }
        }

        setupDynamicTableHeaderContextMenuClass() {
            this.#DynamicTableHeaderContextMenuClass ??= class extends window.qBittorrent.ContextMenu.ContextMenu {
                updateMenuItems() {
                    for (let i = 0; i < this.dynamicTable.columns.length; ++i) {
                        if (this.dynamicTable.columns[i].caption === "")
                            continue;
                        if (this.dynamicTable.columns[i].visible !== "0")
                            this.setItemChecked(this.dynamicTable.columns[i].name, true);
                        else
                            this.setItemChecked(this.dynamicTable.columns[i].name, false);
                    }
                }
            };
        }

        showColumn(columnName, show) {
            this.columns[columnName].visible = show ? "1" : "0";
            localPreferences.set(`column_${columnName}_visible_${this.dynamicTableDivId}`, show ? "1" : "0");
            this.updateColumn(columnName);
            this.columns[columnName].onVisibilityChange?.(columnName);
        }

        #calculateColumnBodyWidth(column) {
            const bodyColumn = this.getRowCells(this.fixedTableHeader)[this.getColumnPos(column.name)];
            const columnIndex = this.columnsWithCells().indexOf(column);
            const canvas = document.createElement("canvas");
            const context = canvas.getContext("2d");
            context.font = window.getComputedStyle(bodyColumn, null).getPropertyValue("font");

            const longestTd = { value: "", width: 0 };
            for (const tr of this.getTrs()) {
                let td = this.getRowCells(tr)[columnIndex];
                if (td === undefined) {
                    td = document.createElement("td");
                    column.updateTd(td, this.rows.get(tr.rowId));
                }

                const buffer = column.calculateBuffer(tr.rowId);
                const valueWidth = context.measureText(td.textContent).width;
                if ((valueWidth + buffer) > (longestTd.width)) {
                    longestTd.value = td.textContent;
                    longestTd.width = valueWidth + buffer;
                }
            }

            // slight buffer to prevent clipping
            return longestTd.width + 10;
        }

        #setColumnWidth(columnName, width) {
            const column = this.columns[columnName];
            column.width = width;

            const pos = this.getColumnPos(column.name);
            const style = `width: ${column.width}px; ${column.style}`;
            this.getRowCells(this.fixedTableHeader)[pos].style.cssText = style;
            this.colgroup.children[pos].style.width = `${column.width}px`;
            this.fixedTableHeaderColgroup.children[pos].style.width = `${column.width}px`;
            // rerender on column resize
            this.rerender(this.renderedRows);

            column.onResize?.(column.name);
        }

        autoResizeColumn(columnName) {
            const column = this.columns[columnName];

            let width = column.staticWidth ?? 0;
            if (column.staticWidth === null) {
                // check required min body width
                const bodyTextWidth = this.#calculateColumnBodyWidth(column);

                // check required min header width
                const columnIndex = this.getColumnPos(column.name);
                const headColumn = document.getElementById(this.dynamicTableFixedHeaderDivId).querySelectorAll("tr>th")[columnIndex];
                const canvas = document.createElement("canvas");
                const context = canvas.getContext("2d");
                context.font = window.getComputedStyle(headColumn, null).getPropertyValue("font");
                const columnTitle = column.caption;
                const sortedIconWidth = 20;
                const headTextWidth = context.measureText(columnTitle).width + sortedIconWidth;

                width = Math.max(headTextWidth, bodyTextWidth);
            }

            this.#setColumnWidth(column.name, width);
            this.saveColumnWidth(column.name);
        }

        saveColumnWidth(columnName) {
            localPreferences.set(`column_${columnName}_width_${this.dynamicTableDivId}`, this.columns[columnName].width);
        }

        setupHeaderMenu() {
            this.setupDynamicTableHeaderContextMenuClass();

            const menuId = `${this.dynamicTableDivId}_headerMenu`;

            // replace the menu of an earlier table, whose listeners would keep that table alive
            document.getElementById(menuId)?.remove();
            const ul = document.createElement("ul");
            ul.id = menuId;
            ul.className = "contextMenu scrollableMenu";

            const createLi = (columnName, text) => {
                const anchor = document.createElement("a");
                anchor.href = `#${columnName}`;
                anchor.textContent = text;

                const img = document.createElement("img");
                img.src = "images/checked-completed.svg";
                anchor.prepend(img);

                const listItem = document.createElement("li");
                listItem.appendChild(anchor);

                return listItem;
            };

            const actions = {
                autoResizeAction: function(element, ref, action) {
                    this.autoResizeColumn(element.columnName);
                }.bind(this),

                autoResizeAllAction: function(element, ref, action) {
                    for (const { name } of this.columns)
                        this.autoResizeColumn(name);
                }.bind(this),
            };

            const onMenuItemClicked = function(element, ref, action) {
                this.showColumn(action, this.columns[action].visible === "0");
            }.bind(this);

            for (let i = 0; i < this.columns.length; ++i) {
                const text = this.columns[i].caption;
                if (text === "")
                    continue;
                ul.appendChild(createLi(this.columns[i].name, text));
                actions[this.columns[i].name] = onMenuItemClicked;
            }

            const createResizeElement = (text, href) => {
                const anchor = document.createElement("a");
                anchor.href = href;
                anchor.textContent = text;

                const li = document.createElement("li");
                li.appendChild(anchor);
                return li;
            };

            const autoResizeAllElement = createResizeElement("QBT_TR_JS(Resize All)QBT_TR[CONTEXT=ListWidget]", "#autoResizeAllAction");
            const autoResizeElement = createResizeElement("QBT_TR_JS(Resize)QBT_TR[CONTEXT=ListWidget]", "#autoResizeAction");

            ul.firstElementChild.classList.add("separator");
            ul.insertBefore(autoResizeAllElement, ul.firstElementChild);
            ul.insertBefore(autoResizeElement, ul.firstElementChild);
            document.body.append(ul);

            this.headerContextMenu = new this.#DynamicTableHeaderContextMenuClass({
                targets: `#${this.dynamicTableFixedHeaderDivId} tr th`,
                actions: actions,
                menu: menuId,
                offsets: {
                    x: 0,
                    y: 2
                }
            });

            this.headerContextMenu.dynamicTable = this;
        }

        initColumns() {}

        newColumn(name, style, caption, defaultWidth, defaultVisible) {
            const column = {};
            column["name"] = name;
            column["title"] = name;
            column["visible"] = localPreferences.get(`column_${name}_visible_${this.dynamicTableDivId}`, (defaultVisible ? "1" : "0"));
            column["force_hide"] = false;
            column["caption"] = caption;
            column["style"] = style;
            if (defaultWidth !== -1)
                column["width"] = Number(localPreferences.get(`column_${name}_width_${this.dynamicTableDivId}`, defaultWidth));
            column["dataProperties"] = [name];
            column["getRowValue"] = function(row, pos) {
                if (pos === undefined)
                    pos = 0;
                return row["full_data"][this.dataProperties[pos]];
            };
            column["compareRows"] = function(row1, row2) {
                const value1 = this.getRowValue(row1);
                const value2 = this.getRowValue(row2);
                if ((typeof(value1) === "number") && (typeof(value2) === "number"))
                    return compareNumbers(value1, value2);
                return window.qBittorrent.Misc.naturalSortCollator.compare(value1, value2);
            };
            column["updateTd"] = function(td, row) {
                const value = this.getRowValue(row);
                setCellText(td, value);
                td.title = value;
            };
            column["isVisible"] = function() {
                return (this.visible === "1") && !this.force_hide;
            };
            column["onResize"] = null;
            column["onVisibilityChange"] = null;
            column["staticWidth"] = null;
            column["calculateBuffer"] = () => 0;
            this.columns.push(column);
            this.columns[name] = column;

            const col = document.createElement("col");
            col.style.width = `${column.width}px`;
            this.colgroup.append(col);

            const headerCol = document.createElement("col");
            headerCol.style.width = `${column.width}px`;
            this.fixedTableHeaderColgroup.append(headerCol);

            this.fixedTableHeader.append(document.createElement("th"));
        }

        loadColumnsOrder() {
            const savedOrder = localPreferences.get(`columns_order_${this.dynamicTableDivId}`);
            if ((savedOrder === null) || (savedOrder === undefined))
                return;

            const byName = new Map(this.columns.map(column => [column.name, column]));

            // Build the desired column order. A Set keeps names unique while
            // preserving their saved order.
            const order = new Set();
            for (const name of savedOrder.split(",")) {
                // skip names that no longer exist as columns
                if (byName.has(name))
                    order.add(name);
            }

            // Append columns that were added after the order was saved so that
            // every column appears exactly once.
            for (const column of this.columns)
                order.add(column.name);

            // Reorder the columns array in place to match the desired order.
            // The array is mutated rather than replaced so its named properties
            // are preserved.
            const orderedNames = [...order];
            for (let i = 0; i < this.columns.length; ++i)
                this.columns[i] = byName.get(orderedNames[i]);
        }

        saveColumnsOrder() {
            let val = "";
            for (let i = 0; i < this.columns.length; ++i) {
                if (i > 0)
                    val += ",";
                val += this.columns[i].name;
            }
            localPreferences.set(`columns_order_${this.dynamicTableDivId}`, val);
        }

        updateTableHeaders() {
            this.updateHeader(this.fixedTableHeader);
            const cols = this.colgroup.children;
            const headerCols = this.fixedTableHeaderColgroup.children;
            for (let i = 0; i < this.columns.length; ++i) {
                const width = `${this.columns[i].width}px`;
                const visible = this.columns[i].isVisible();
                cols[i].style.width = width;
                cols[i].classList.toggle("invisible", !visible);
                headerCols[i].style.width = width;
                headerCols[i].classList.toggle("invisible", !visible);
            }
            this.setSortedColumnIcon(this.sortedColumn, null, (this.reverseSort === "1"));
        }

        updateHeader(header) {
            const ths = this.getRowCells(header);
            for (const [i, th] of ths.entries()) {
                if (th.columnName !== this.columns[i].name) {
                    th.title = this.columns[i].caption;
                    th.textContent = this.columns[i].caption;
                    th.style.cssText = `width: ${this.columns[i].width}px; ${this.columns[i].style}`;
                    th.columnName = this.columns[i].name;
                    th.className = `column_${th.columnName}`;
                    th.classList.toggle("invisible", ((this.columns[i].visible === "0") || this.columns[i].force_hide));
                }
            }
        }

        getColumnPos(columnName) {
            for (let i = 0; i < this.columns.length; ++i) {
                if (this.columns[i].name === columnName)
                    return i;
            }
            return -1;
        }

        columnsWithCells() {
            return this.columns;
        }

        updateColumn(columnName, updateCellData = false) {
            const column = this.columns[columnName];
            const pos = this.getColumnPos(columnName);
            const fths = this.getRowCells(this.fixedTableHeader);
            const action = column.isVisible() ? "remove" : "add";
            fths[pos].classList[action]("invisible");
            this.colgroup.children[pos].classList[action]("invisible");
            this.fixedTableHeaderColgroup.children[pos].classList[action]("invisible");

            const columnsWithCells = this.columnsWithCells();
            if (this.cachedElements.some(tr => (tr.children.length !== columnsWithCells.length))) {
                this.cachedElements = [];
                this.tableBody.replaceChildren();
                this.rerender(this.renderedRows);
                return;
            }

            const cellPos = columnsWithCells.indexOf(column);
            if (cellPos === -1)
                return;

            for (const tr of this.cachedElements) {
                const td = this.getRowCells(tr)[cellPos];
                td.classList[action]("invisible");
                if (updateCellData && (tr.parentElement === this.tableBody))
                    column.updateTd(td, this.rows.get(tr.rowId));
            }
        }

        getSortedColumn() {
            return localPreferences.get(`sorted_column_${this.dynamicTableDivId}`);
        }

        /**
         * @param {string} column name to sort by
         * @param {string|null} reverse defaults to implementation-specific behavior when not specified. Should only be passed when restoring previous state.
         */
        setSortedColumn(column, reverse = null) {
            if (column !== this.sortedColumn) {
                const oldColumn = this.sortedColumn;
                this.secondarySortedColumn = oldColumn;
                this.secondaryReverseSort = this.reverseSort;
                this.sortedColumn = column;
                this.reverseSort = reverse ?? "0";
                this.setSortedColumnIcon(column, oldColumn, (this.reverseSort === "1"));
            }
            else {
                // Toggle sort order
                this.reverseSort = reverse ?? (this.reverseSort === "0" ? "1" : "0");
                this.setSortedColumnIcon(column, null, (this.reverseSort === "1"));
            }
            localPreferences.set(`sorted_column_${this.dynamicTableDivId}`, column);
            localPreferences.set(`reverse_sort_${this.dynamicTableDivId}`, this.reverseSort);
            if (this.secondarySortedColumn !== null) {
                localPreferences.set(`secondary_sorted_column_${this.dynamicTableDivId}`, this.secondarySortedColumn);
                localPreferences.set(`secondary_reverse_sort_${this.dynamicTableDivId}`, this.secondaryReverseSort);
            }
            this.updateTable(false);
        }

        rowComparator() {
            const primary = this.columns[this.sortedColumn];
            const isPrimaryReverse = this.reverseSort === "1";
            const secondaryName = this.secondarySortedColumn;
            const secondary = (secondaryName && (secondaryName !== this.sortedColumn))
                ? this.columns[secondaryName] : null;
            const isSecondaryReverse = this.secondaryReverseSort === "1";
            return (row1, row2) => {
                const result = primary.compareRows(row1, row2);
                if (result !== 0)
                    return isPrimaryReverse ? -result : result;
                if (!secondary)
                    return 0;
                const subResult = secondary.compareRows(row1, row2);
                return isSecondaryReverse ? -subResult : subResult;
            };
        }

        setSortedColumnIcon(newColumn, oldColumn, isReverse) {
            const getCol = (headerDivId, colName) => {
                const colElem = document.querySelectorAll(`#${headerDivId} .column_${colName}`);
                if (colElem.length === 1)
                    return colElem[0];
                return null;
            };

            const colElem = getCol(this.dynamicTableFixedHeaderDivId, newColumn);
            if (colElem !== null) {
                colElem.classList.add("sorted");
                colElem.classList.toggle("reverse", isReverse);
            }
            const oldColElem = getCol(this.dynamicTableFixedHeaderDivId, oldColumn);
            if (oldColElem !== null)
                oldColElem.classList.remove("sorted", "reverse");
        }

        getSelectedRowId() {
            if (this.selectedRows.length > 0)
                return this.selectedRows[0];
            return "";
        }

        isRowSelected(rowId) {
            return this.selectedRows.includes(rowId);
        }

        setupAltRow() {
            const useAltRowColors = (clientData.get("use_alt_row_colors") ?? true) === true;
            if (useAltRowColors)
                document.getElementById(this.dynamicTableDivId).classList.add("altRowColors");
        }

        selectAll() {
            this.deselectAll();
            for (const row of this.getFilteredAndSortedRows())
                this.selectedRows.push(row.rowId);
            this.setRowClass();
        }

        deselectAll() {
            this.selectedRows.length = 0;
        }

        selectRow(rowId) {
            this.selectedRows.push(rowId);
            this.setRowClass();
            this.onSelectedRowChanged();
        }

        deselectRow(rowId) {
            window.qBittorrent.Misc.filterInPlace(this.selectedRows, (selectedRow => selectedRow !== rowId));
            this.setRowClass();
            this.onSelectedRowChanged();
        }

        selectRows(rowId1, rowId2) {
            this.deselectAll();
            if (rowId1 === rowId2) {
                this.selectRow(rowId1);
                return;
            }

            let select = false;
            for (const row of this.getFilteredAndSortedRows()) {
                if ((row.rowId === rowId1) || (row.rowId === rowId2)) {
                    select = !select;
                    this.selectedRows.push(row.rowId);
                }
                else if (select) {
                    this.selectedRows.push(row.rowId);
                }
            }
            this.setRowClass();
            this.onSelectedRowChanged();
        }

        reselectRows(rowIds) {
            this.deselectAll();
            this.selectedRows = rowIds.slice();
            this.setRowClass();
        }

        selectInverse() {
            const currentSelectedRows = new Set(this.selectedRows);

            const newSelectedRows = this.getFilteredAndSortedRows()
                .filter(row => !currentSelectedRows.has(row.rowId))
                .map(row => row.rowId);

            this.reselectRows(newSelectedRows);
        }

        setRowClass() {
            const selected = new Set(this.selectedRows);
            for (const tr of this.getTrs())
                tr.classList.toggle("selected", selected.has(tr.rowId));
            this.updateTabStop();
        }

        updateTabStop() {
            const rows = [...this.getTrs()].filter((tr) => !tr.classList.contains("invisible") && (tr.style.display !== "none"));
            const stop = rows.find((tr) => tr.rowId === this.focusedRowId)
                ?? rows.find((tr) => tr.classList.contains("selected"))
                ?? rows[0];
            for (const tr of this.getTrs())
                tr.tabIndex = (tr === stop) ? 0 : -1;
        }

        onSelectedRowChanged() {}

        updateRowData(data) {
            // ensure rowId is a string
            const rowId = `${data["rowId"]}`;
            let row;

            if (!this.rows.has(rowId)) {
                row = {
                    full_data: {},
                    rowId: rowId
                };
                this.rows.set(rowId, row);
            }
            else {
                row = this.rows.get(rowId);
            }

            row["data"] = data;
            row.version = ++this.rowVersion;
            for (const x in data) {
                if (!Object.hasOwn(data, x))
                    continue;
                row["full_data"][x] = data[x];
            }
        }

        /**
         * Replaces all rows with the provided set.
         * More efficient than calling clear() + updateRowData() because existing <tr>
         * elements are reused.
         * @param {Map} rows - A Map with rowId as key
         */
        setRows(rows) {
            for (const existingId of this.rows.keys()) {
                const newVal = rows.get(existingId);
                if (newVal !== undefined) {
                    this.updateRowData(newVal);
                    rows.delete(existingId);
                }
                else {
                    this.rows.delete(existingId);
                }
            }
            for (const data of rows.values())
                this.updateRowData(data);
        }

        getTrs() {
            return this.tableBody.querySelectorAll("tr");
        }

        getRowCells(tr) {
            return tr.querySelectorAll("td, th");
        }

        getRow(rowId) {
            return this.rows.get(rowId);
        }

        getFilteredAndSortedRows() {
            const filteredRows = [];

            for (const row of this.getRowValues())
                filteredRows.push(row);

            return this.sortRows(filteredRows);
        }

        /**
         * Sorts like a stable sort of the rows' Map order, starting from the last result so that it mostly finds
         * runs in order.
         * @param {Object[]} rows
         * @returns {Object[]} a new array
         */
        sortRows(rows) {
            const lastCall = this.sortCall;
            const call = ++this.sortCall;
            const added = [];
            for (const [i, row] of rows.entries()) {
                if (row.sortCall !== lastCall)
                    added.push(row);
                row.sortCall = call;
                row.sortIndex = i;
            }

            const sorted = [];
            for (const row of this.sortedRows) {
                if (row.sortCall === call)
                    sorted.push(row);
            }
            for (const row of added)
                sorted.push(row);

            const compare = this.rowComparator();
            sorted.sort((row1, row2) => {
                const result = compare(row1, row2);
                return (result !== 0) ? result : (row1.sortIndex - row2.sortIndex);
            });
            this.sortedRows = sorted;
            return sorted;
        }

        getTrByRowId(rowId) {
            return Array.prototype.find.call(this.getTrs(), (tr => tr.rowId === rowId));
        }

        updateTable(fullUpdate = false) {
            const rows = this.getFilteredAndSortedRows();
            this.filteredRowCount = rows.length;
            const rowIds = new Set(rows.map(row => row.rowId));
            window.qBittorrent.Misc.filterInPlace(this.selectedRows, (selectedRow => rowIds.has(selectedRow)));

            // rerender on table update
            this.rerender(rows);
        }

        rerender(rows = this.getFilteredAndSortedRows(), scrolled = false) {
            // while the list is hidden, updates don't render, so the rows of the last render may be out of date
            if (scrolled && (this.renderedHeight === 0))
                return;
            const rowHeight = this.rowHeight;
            const onlyNewRows = scrolled && (rows === this.renderedRows) && (rowHeight === this.renderedRowHeight);

            // set the scrollable height
            const tableHeight = rows.length * rowHeight;
            if (tableHeight !== this.previousTableHeight) {
                this.previousTableHeight = tableHeight;
                this.table.style.height = `${tableHeight}px`;
            }

            if (this.renderedHeight === 0)
                return;
            this.renderedRows = rows;
            this.renderedRowHeight = rowHeight;
            // show extra rows at top/bottom to reduce flickering
            const extraRowCount = Math.min(20, Math.ceil(1000 / rowHeight));
            // how many rows can be shown in the visible area
            const visibleRowCount = Math.ceil(this.renderedHeight / rowHeight);
            // start position of visible rows, offsetted by renderedOffset
            const firstVisibleRow = Math.min(Math.trunc(this.renderedOffset / rowHeight), (rows.length - 1));
            const startRow = Math.max((firstVisibleRow - extraRowCount), 0);
            const endRow = Math.min((firstVisibleRow + visibleRowCount + extraRowCount), rows.length);

            if (scrolled && rows.slice(startRow, endRow).some(row => ((row !== undefined) && (this.rows.get(row.rowId) !== row)))) {
                this.rerender();
                return;
            }

            const hadFocus = this.tableBody.contains(document.activeElement);
            const leavingElements = new Map();
            for (const tr of this.tableBody.children)
                leavingElements.set(tr.rowId, tr);
            const shownRows = [];
            for (let i = startRow; i < endRow; ++i) {
                const row = rows[i];
                if (row === undefined)
                    continue;
                const offset = i * rowHeight;
                let keptElement = leavingElements.get(row.rowId);
                if (keptElement?.renderedTop === offset)
                    leavingElements.delete(row.rowId);
                else
                    keptElement = undefined;
                shownRows.push({ row: row, offset: offset, keptElement: keptElement });
            }
            // the rows in view are still loading: without any row, WebKit drops the table's height and the scroll position
            if (this.serverSideList && (shownRows.length === 0) && (rows.length > 0) && [...leavingElements.values()].every(tr => (tr.renderedTop < tableHeight)))
                return;
            // Keep recycled rows detached while their identity changes.
            for (const tr of leavingElements.values())
                tr.remove();

            // a row that moves keeps its element, so that a menu gives the focus back to the same row
            const shownIds = new Set(shownRows.map(({ row }) => row.rowId));
            const movedElements = new Map([...leavingElements].filter(([rowId, tr]) => shownIds.has(rowId)));
            const freeElements = this.cachedElements.filter(tr => ((tr.parentNode !== this.tableBody) && (movedElements.get(tr.rowId) !== tr)));
            const updatedElements = [];
            let next = this.tableBody.firstElementChild;
            for (const { row, offset, keptElement } of shownRows) {
                let element = keptElement;
                if (element !== undefined) {
                    next = element.nextElementSibling;
                    if (onlyNewRows)
                        continue;
                    this.updateRowElement(element, row.rowId, offset);
                }
                else {
                    element = movedElements.get(row.rowId) ?? freeElements.pop();
                    if (element !== undefined) {
                        this.updateRowElement(element, row.rowId, offset);
                    }
                    else {
                        element = this.createRowElement(row, offset);
                        this.cachedElements.push(element);
                    }
                    this.tableBody.insertBefore(element, next);
                }
                updatedElements.push({ element: element, kept: (keptElement !== undefined) });
            }

            // update row classes
            this.setRowClass();

            // update visible rows
            const columnsKey = this.skipsUnchangedRows ? this.columns.map(column => `${column.name}:${column.width}`).join() : null;
            for (const { element, kept } of updatedElements) {
                const row = this.rows.get(element.rowId);
                if (kept && (columnsKey !== null) && (element.renderedVersion === row.version) && (element.renderedColumns === columnsKey)) {
                    const tds = this.getRowCells(element);
                    for (const [i, column] of this.columnsWithCells().entries()) {
                        if (column.readsClock)
                            column.updateTd(tds[i], row);
                    }
                    continue;
                }
                this.updateRow(element, true);
                element.renderedVersion = row.version;
                element.renderedColumns = columnsKey;
            }

            // restore focus so keyboard navigation continues working
            if (hadFocus && !this.tableBody.contains(document.activeElement)) {
                const ownTr = this.getTrByRowId(this.focusedRowId) ?? this.getTrByRowId(this.getSelectedRowId());
                const firstInView = (shownRows.find(({ offset }) => (offset >= this.renderedOffset)) ?? shownRows.at(-1))?.row;
                (ownTr ?? this.getTrByRowId(firstInView?.rowId))?.focus({ preventScroll: true });
                this.hasStandInFocus ||= (ownTr === undefined);
            }
        }

        createRowElement(row, top = -1) {
            const tr = document.createElement("tr");
            // set tabindex so element receives keydown events
            // more info: https://developer.mozilla.org/en-US/docs/Web/API/Element/keydown_event
            tr.tabIndex = -1;

            for (const column of this.columnsWithCells()) {
                const td = document.createElement("td");
                td.className = `column_${column.name}`;
                if (!column.isVisible())
                    td.classList.add("invisible");
                tr.append(td);
            }

            this.updateRowElement(tr, row.rowId, top);

            // update context menu
            this.contextMenu?.addTarget(tr);
            return tr;
        }

        updateRowElement(tr, rowId, top) {
            tr.dataset.rowId = rowId;
            tr.rowId = rowId;

            tr.className = (((top / this.renderedRowHeight) % 2) === 0) ? "isAltRow" : "";

            tr.style.position = "absolute";
            // for rerender(), as style.top reads back offsets of 1,000,000px or more rounded
            tr.renderedTop = top;
            tr.style.top = `${top}px`;
            tr.style.height = `${this.renderedRowHeight}px`;
        }

        getRowData(row, fullUpdate) {
            return row[fullUpdate ? "full_data" : "data"];
        }

        updateRow(tr, fullUpdate) {
            const row = this.rows.get(tr.rowId);
            const data = this.getRowData(row, fullUpdate);

            const tds = this.getRowCells(tr);
            const widths = this.columns.map(column => column.width).join();
            const setWidths = (tr.columnWidths !== widths);
            tr.columnWidths = widths;
            for (const [i, column] of this.columnsWithCells().entries()) {
                // required due to position: absolute breaks table layout
                if (setWidths) {
                    tds[i].style.width = `${column.width}px`;
                    tds[i].style.maxWidth = `${column.width}px`;
                }
                if (column.dataProperties.some(prop => Object.hasOwn(data, prop)))
                    column.updateTd(tds[i], row);
            }
            row.data = {};
        }

        removeRow(rowId) {
            window.qBittorrent.Misc.filterInPlace(this.selectedRows, (selectedRow => selectedRow !== rowId));
            this.rows.delete(rowId);
            // callers update the virtual list once, after removing all rows
        }

        clear() {
            this.deselectAll();
            this.rows.clear();
            this.sortedRows = [];
            this.rerender();
        }

        selectedRowsIds() {
            return this.selectedRows.slice();
        }

        getRowIds() {
            return this.rows.keys();
        }

        getRowValues() {
            return this.rows.values();
        }

        getRowItems() {
            return this.rows.entries();
        }

        getRowSize() {
            return this.rows.size;
        }
    }

    const SERVER_SIDE_LIST_THRESHOLD = 10000;
    const CARD_COLUMNS = new Set(["priority", "name", "progress", "status", "eta", "size", "dlspeed", "upspeed"]);

    const openContextMenu = (button, clickEvent) => {
        // this click would close the menu again
        clickEvent.stopPropagation();
        const { left, bottom } = button.getBoundingClientRect();
        button.dispatchEvent(new MouseEvent("contextmenu", { bubbles: true, cancelable: true, clientX: left, clientY: bottom }));
    };

    class TorrentsTable extends DynamicTable {
        // a torrent's cells show only its own data, so rerender() can skip the rows that didn't change
        skipsUnchangedRows = true;

        // on phones each torrent is a card
        showsCards = false;

        get rowHeight() {
            return this.showsCards ? 112 : super.rowHeight;
        }

        setupVirtualList() {
            this.densityRowHeight = (clientData.get("display_density") === "compact") ? 18 : 22;
            this.showsCards = screenQueries.phone.matches;
            this.updateHeaderMenu();
            super.setupVirtualList();
            screenQueries.phone.addEventListener("change", (event) => {
                const hadFocus = this.tableBody.contains(document.activeElement);
                this.showsCards = event.matches;
                this.updateHeaderMenu();
                // cards and table rows have different cells
                this.cachedElements = [];
                // Chromium lays out the page before it removes the focused row, so the other rows go first
                for (const tr of this.getTrs()) {
                    if (!tr.contains(document.activeElement))
                        tr.remove();
                }
                this.tableBody.replaceChildren();
                this.changeRowHeight();
                if (hadFocus)
                    this.getTrByRowId(this.focusedRowId)?.focus({ preventScroll: true });
            });
        }

        setupHeaderMenu() {
            super.setupHeaderMenu();
            const button = document.getElementById("cardsColumnsButton");
            this.headerContextMenu.addTarget(button);
            button.addEventListener("click", (event) => { openContextMenu(button, event); });
        }

        updateHeaderMenu() {
            for (const li of this.headerContextMenu.menu.children) {
                const action = li.firstElementChild.hash.slice(1);
                li.classList.toggle("invisible", (this.showsCards && !CARD_COLUMNS.has(action)));
            }
        }

        setSortedColumnIcon(newColumn, oldColumn, isReverse) {
            super.setSortedColumnIcon(newColumn, oldColumn, isReverse);
            document.getElementById("cardsSortColumn").value = this.columns[newColumn].name;
            document.getElementById("cardsSortOrder").ariaPressed = String(isReverse);
        }

        createRowElement(row, top) {
            const tr = super.createRowElement(row, top);
            if (this.showsCards)
                tr.append(document.getElementById("cardTemplate").content.cloneNode(true));
            return tr;
        }

        // a new torrent keeps the object from the sync answer instead of a copy
        updateRowData(data) {
            const rowId = `${data["rowId"]}`;
            if (this.rows.has(rowId))
                super.updateRowData(data);
            else
                this.rows.set(rowId, { full_data: data, rowId: rowId, data: data, version: ++this.rowVersion });
        }

        clear() {
            if (this.serverSideList)
                return;
            super.clear();
        }

        // The server-side list, for very many torrents: the server filters and sorts them (torrents/window), and only
        // the rows around the view are loaded, with each filter's count. Chosen when the page loads.
        windowTotal = 0;
        windowOffset = 0;
        windowRows = [];
        windowCounts = null;
        windowCountsText = "";
        windowToken = "";
        windowSequence = 0;
        windowTimer = -1;
        isWindowLoading = false;
        narrowedFilters = null;
        isNarrowing = false;
        selectionRequest = 0;
        onWindowCountsChanged = null;

        async chooseList() {
            try {
                const response = await fetch("api/v2/torrents/count", { method: "GET", cache: "no-store" });
                this.serverSideList = response.ok && (Number(await response.text()) > SERVER_SIDE_LIST_THRESHOLD);
            }
            catch (error) {
                console.error(`Failed to count the torrents. Reason: "${error}".`);
            }
        }

        windowParams() {
            const params = new URLSearchParams();
            if (selectedStatus !== "all")
                params.set("filter", selectedStatus);
            if (selectedCategory === CATEGORIES_UNCATEGORIZED)
                params.set("category", "");
            else if (window.qBittorrent.Client.categoryMap.has(selectedCategory))
                params.set("category", selectedCategory);
            if (selectedTag === TAGS_UNTAGGED)
                params.set("tag", "");
            else if (window.qBittorrent.Client.tagMap.has(selectedTag))
                params.set("tag", selectedTag);
            switch (selectedTracker) {
                case TRACKERS_ALL:
                    break;
                case TRACKERS_TRACKERLESS:
                    params.set("tracker", "");
                    break;
                case TRACKERS_ERROR:
                    params.set("announce", "error");
                    break;
                case TRACKERS_ANNOUNCE_ERROR:
                    params.set("announce", "other");
                    break;
                case TRACKERS_WARNING:
                    params.set("announce", "warning");
                    break;
                default:
                    params.set("tracker", selectedTracker);
                    break;
            }
            const search = document.getElementById("torrentsFilterInput").value.trim();
            if (search.length > 0) {
                params.set("search", search);
                params.set("searchField", document.getElementById("torrentsFilterSelect").value);
                if (document.getElementById("torrentsFilterRegexBox").checked)
                    params.set("regex", "true");
            }
            params.set("sort", (this.columns[this.sortedColumn] ?? this.columns[0]).name);
            if (this.reverseSort === "1")
                params.set("reverse", "true");
            return params;
        }

        requestWindow(delay) {
            if (this.windowTimer !== -1)
                return;
            this.windowTimer = setTimeout(() => {
                this.windowTimer = -1;
                this.fetchWindow(false);
            }, delay);
        }

        requestRowsInView() {
            const first = Math.floor(this.renderedOffset / this.rowHeight);
            const last = Math.min(this.windowTotal, Math.ceil((this.renderedOffset + this.renderedHeight) / this.rowHeight));
            if (!this.isWindowLoading && ((first < this.windowOffset) || (last > (this.windowOffset + this.windowRows.length))))
                this.requestWindow(30);
        }

        async fetchWindow(withCounts = true) {
            clearTimeout(this.windowTimer);
            this.windowTimer = -1;
            const sequence = ++this.windowSequence;
            this.isWindowLoading = true;
            const { renderedOffset, renderedHeight } = this;
            const shown = Math.ceil(renderedHeight / this.rowHeight) + 1;
            const first = Math.floor(renderedOffset / this.rowHeight);
            const filters = this.viewFilters();
            const params = this.windowParams();
            params.set("offset", Math.max(0, (first - shown)));
            params.set("limit", Math.min(1000, (shown * 3)));
            if (!withCounts)
                params.set("counts", "false");
            params.set("token", this.windowToken);
            const url = new URL("api/v2/torrents/window", window.location);
            url.search = params;
            try {
                const response = await fetch(url, { method: "GET", cache: "no-store" });
                if (!response.ok || (sequence !== this.windowSequence))
                    return;
                const answer = await response.json();
                if (sequence === this.windowSequence)
                    this.applyWindow(answer, filters);
            }
            catch (error) {
                console.error(`Failed to load the torrents in view. Reason: "${error}".`);
            }
            finally {
                if (sequence === this.windowSequence)
                    this.isWindowLoading = false;
            }
            // the list was scrolled on while the answer was on its way
            if ((this.renderedOffset !== renderedOffset) || (this.renderedHeight !== renderedHeight))
                this.requestRowsInView();
        }

        viewFilters() {
            const params = this.windowParams();
            params.delete("sort");
            params.delete("reverse");
            return params.toString();
        }

        applyWindow(answer, filters) {
            // the rows and counts here are the ones this request would have received, only the times since the last
            // activity go on
            if (answer.unchanged === true) {
                if (this.columns.some((column) => column.readsClock && column.isVisible()))
                    super.rerender(this.getFilteredAndSortedRows());
                if (filters !== this.narrowedFilters)
                    this.narrowSelection(filters);
                return;
            }
            this.windowToken = answer.token;
            const rows = new Map();
            const windowRows = [];
            for (const data of answer.torrents) {
                data.rowId = data.hash;
                data.status = data.state;
                const row = { full_data: data, rowId: data.hash, data: data, version: ++this.rowVersion };
                rows.set(row.rowId, row);
                windowRows.push(row);
            }
            const hasFewer = answer.total < this.windowTotal;
            this.rows = rows;
            this.windowRows = windowRows;
            this.windowOffset = answer.offset;
            this.windowTotal = answer.total;
            super.rerender(this.getFilteredAndSortedRows());
            let countsChanged = false;
            if (answer.counts !== undefined) {
                const countsText = JSON.stringify(answer.counts);
                if (countsText !== this.windowCountsText) {
                    this.windowCountsText = countsText;
                    this.windowCounts = answer.counts;
                    countsChanged = true;
                    this.onWindowCountsChanged?.();
                }
            }
            // without a filter, only a removed torrent leaves the view
            if ((filters !== this.narrowedFilters) || hasFewer || (countsChanged && (filters.length > 0)))
                this.narrowSelection(filters);
        }

        async narrowSelection(filters) {
            // one request at a time, the next answer asks again
            this.narrowedFilters = this.isNarrowing ? null : filters;
            const here = new Set(this.windowRows.map((row) => row.rowId));
            const elsewhere = this.selectedRows.filter((rowId) => !here.has(rowId));
            if (this.isNarrowing || (elsewhere.length === 0) || (filters !== this.viewFilters()))
                return;
            // with the view's order too: the server keeps only the last few orders, and another one would push out the
            // oldest
            const params = this.windowParams();
            params.set("hashes", elsewhere.join("|"));
            this.isNarrowing = true;
            const answer = await this.hashesRequest(params);
            this.isNarrowing = false;
            if (answer === null)
                this.narrowedFilters = null;
            if ((answer === null) || (filters !== this.viewFilters()))
                return;
            const kept = new Set(answer.hashes);
            const dropped = new Set(elsewhere.filter((rowId) => !kept.has(rowId)));
            if (dropped.size === 0)
                return;
            const current = this.getSelectedRowId();
            window.qBittorrent.Misc.filterInPlace(this.selectedRows, (rowId) => !dropped.has(rowId));
            this.setRowClass();
            if (this.getSelectedRowId() !== current)
                this.onSelectedRowChanged();
        }

        async hashesRequest(params) {
            params.set("hashesOnly", "true");
            params.set("counts", "false");
            try {
                const response = await fetch("api/v2/torrents/window", { method: "POST", body: params });
                return response.ok ? await response.json() : null;
            }
            catch (error) {
                console.error(`Failed to load the torrents' hashes. Reason: "${error}".`);
                return null;
            }
        }

        async serverHashes() {
            const answer = await this.hashesRequest(this.windowParams());
            return answer?.hashes ?? null;
        }

        async trackerUrls(host) {
            if (!this.serverSideList)
                return [...trackerMap.get(host).keys()];
            try {
                const response = await fetch("api/v2/torrents/window", {
                    method: "POST",
                    body: new URLSearchParams({ trackerUrls: host })
                });
                return response.ok ? (await response.json()).trackerUrls : [];
            }
            catch (error) {
                console.error(`Failed to load the tracker's URLs. Reason: "${error}".`);
                return [];
            }
        }

        updateTable(fullUpdate = false) {
            if (!this.serverSideList) {
                super.updateTable(fullUpdate);
                return;
            }
            this.requestWindow(0);
        }

        rerender(rows = this.getFilteredAndSortedRows(), scrolled = false) {
            super.rerender(rows, scrolled);
            if (this.serverSideList)
                this.requestRowsInView();
        }

        getRow(rowId) {
            const row = this.rows.get(rowId);
            if ((row === undefined) && this.serverSideList)
                return { rowId: rowId, full_data: { hash: rowId } };
            return row;
        }

        isRowLoaded(rowId) {
            return this.rows.has(rowId);
        }

        async getRowsData(rowIds, fields) {
            const data = new Map(rowIds.map((rowId) => [rowId, this.rows.get(rowId)?.full_data]));
            const missing = rowIds.filter((rowId) => data.get(rowId) === undefined);
            // in parts, WebKit gives up on an answer after a minute
            for (let i = 0; i < missing.length; i += 10000) {
                const response = await fetch("api/v2/torrents/info", {
                    method: "POST",
                    body: new URLSearchParams({
                        hashes: missing.slice(i, (i + 10000)).join("|"),
                        fields: ["hash", ...fields].join("|")
                    })
                });
                if (!response.ok)
                    throw new Error(`Failed to load the selected torrents: ${response.status}`);
                for (const torrent of await response.json())
                    data.set(torrent.hash, torrent);
            }
            for (const rowId of missing) {
                if (data.get(rowId) === undefined)
                    data.delete(rowId);
            }
            return data;
        }

        selectAll() {
            if (!this.serverSideList) {
                super.selectAll();
                return;
            }
            const filters = this.viewFilters();
            const request = ++this.selectionRequest;
            this.serverHashes().then((hashes) => {
                if ((hashes === null) || (filters !== this.viewFilters()) || (request !== this.selectionRequest))
                    return;
                this.selectedRows = hashes;
                this.setRowClass();
            });
        }

        deselectAll() {
            ++this.selectionRequest;
            super.deselectAll();
        }

        selectInverse() {
            if (!this.serverSideList) {
                super.selectInverse();
                return;
            }
            const filters = this.viewFilters();
            const request = ++this.selectionRequest;
            this.serverHashes().then((hashes) => {
                if ((hashes === null) || (filters !== this.viewFilters()) || (request !== this.selectionRequest))
                    return;
                const selected = new Set(this.selectedRows);
                this.reselectRows(hashes.filter((hash) => !selected.has(hash)));
            });
        }

        selectRows(rowId1, rowId2) {
            if (!this.serverSideList || (rowId1 === rowId2)) {
                super.selectRows(rowId1, rowId2);
                return;
            }
            const places = this.windowRows.map((row) => row.rowId);
            const first = places.indexOf(rowId1);
            const second = places.indexOf(rowId2);
            if ((first >= 0) && (second >= 0)) {
                this.reselectRows(places.slice(Math.min(first, second), (Math.max(first, second) + 1)));
                this.onSelectedRowChanged();
                return;
            }
            for (const rowId of [rowId1, rowId2]) {
                if (!this.isRowSelected(rowId))
                    this.selectedRows.push(rowId);
            }
            this.setRowClass();
            this.selectRange(rowId1, rowId2);
        }

        async selectRange(rowId1, rowId2) {
            const filters = this.viewFilters();
            const request = ++this.selectionRequest;
            const params = this.windowParams();
            const ends = await this.hashesRequest(new URLSearchParams([...params, ["hashes", `${rowId1}|${rowId2}`]]));
            if ((ends === null) || (filters !== this.viewFilters()) || (request !== this.selectionRequest))
                return;
            let range = [];
            if (ends.places.length > 0) {
                params.set("offset", ends.places[0]);
                params.set("limit", (ends.places.length === 2) ? (ends.places[1] - ends.places[0] + 1) : Number.MAX_SAFE_INTEGER);
                const answer = await this.hashesRequest(params);
                if ((answer === null) || (filters !== this.viewFilters()) || (request !== this.selectionRequest))
                    return;
                range = answer.hashes;
            }
            this.reselectRows(range);
            this.onSelectedRowChanged();
        }

        columnsWithCells() {
            return this.columns.filter(column => column.isVisible() && (!this.showsCards || CARD_COLUMNS.has(column.name)));
        }

        initColumns() {
            this.newColumn("priority", "", "#", 30, true);
            this.newColumn("state_icon", "", "QBT_TR_JS(Status Icon)QBT_TR[CONTEXT=TransferListModel]", 30, false);
            this.newColumn("name", "", "QBT_TR_JS(Name)QBT_TR[CONTEXT=TransferListModel]", 200, true);
            this.newColumn("size", "", "QBT_TR_JS(Size)QBT_TR[CONTEXT=TransferListModel]", 100, true);
            this.newColumn("total_size", "", "QBT_TR_JS(Total Size)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("progress", "", "QBT_TR_JS(Progress)QBT_TR[CONTEXT=TransferListModel]", 85, true);
            this.newColumn("status", "", "QBT_TR_JS(Status)QBT_TR[CONTEXT=TransferListModel]", 100, true);
            this.newColumn("num_seeds", "", "QBT_TR_JS(Seeds)QBT_TR[CONTEXT=TransferListModel]", 100, true);
            this.newColumn("num_leechs", "", "QBT_TR_JS(Peers)QBT_TR[CONTEXT=TransferListModel]", 100, true);
            this.newColumn("dlspeed", "", "QBT_TR_JS(Down Speed)QBT_TR[CONTEXT=TransferListModel]", 100, true);
            this.newColumn("upspeed", "", "QBT_TR_JS(Up Speed)QBT_TR[CONTEXT=TransferListModel]", 100, true);
            this.newColumn("eta", "", "QBT_TR_JS(ETA)QBT_TR[CONTEXT=TransferListModel]", 100, true);
            this.newColumn("ratio", "", "QBT_TR_JS(Ratio)QBT_TR[CONTEXT=TransferListModel]", 100, true);
            this.newColumn("popularity", "", "QBT_TR_JS(Popularity)QBT_TR[CONTEXT=TransferListModel]", 100, true);
            this.newColumn("category", "", "QBT_TR_JS(Category)QBT_TR[CONTEXT=TransferListModel]", 100, true);
            this.newColumn("tags", "", "QBT_TR_JS(Tags)QBT_TR[CONTEXT=TransferListModel]", 100, true);
            this.newColumn("creation_date", "", "QBT_TR_JS(Created On)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("added_on", "", "QBT_TR_JS(Added On)QBT_TR[CONTEXT=TransferListModel]", 100, true);
            this.newColumn("completion_on", "", "QBT_TR_JS(Completed On)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("tracker", "", "QBT_TR_JS(Tracker)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("dl_limit", "", "QBT_TR_JS(Down Limit)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("up_limit", "", "QBT_TR_JS(Up Limit)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("downloaded", "", "QBT_TR_JS(Downloaded)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("uploaded", "", "QBT_TR_JS(Uploaded)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("downloaded_session", "", "QBT_TR_JS(Session Downloaded)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("uploaded_session", "", "QBT_TR_JS(Session Uploaded)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("amount_left", "", "QBT_TR_JS(Remaining)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("time_active", "", "QBT_TR_JS(Time Active)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("save_path", "", "QBT_TR_JS(Save path)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("completed", "", "QBT_TR_JS(Completed)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("max_ratio", "", "QBT_TR_JS(Ratio Limit)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("seen_complete", "", "QBT_TR_JS(Last Seen Complete)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("last_activity", "", "QBT_TR_JS(Last Activity)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("availability", "", "QBT_TR_JS(Availability)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("download_path", "", "QBT_TR_JS(Incomplete Save Path)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("infohash_v1", "", "QBT_TR_JS(Info Hash v1)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("infohash_v2", "", "QBT_TR_JS(Info Hash v2)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("reannounce", "", "QBT_TR_JS(Reannounce In)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("private", "", "QBT_TR_JS(Private)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("super_seeding", "", "QBT_TR_JS(Super Seeding)QBT_TR[CONTEXT=TransferListModel]", 100, false);
            this.newColumn("auto_tmm", "", "QBT_TR_JS(Management Mode)QBT_TR[CONTEXT=TransferListModel]", 100, false);

            this.columns["state_icon"].dataProperties[0] = "state";
            this.columns["name"].dataProperties.push("state");
            this.columns["num_seeds"].dataProperties.push("num_complete");
            this.columns["num_leechs"].dataProperties.push("num_incomplete");
            this.columns["time_active"].dataProperties.push("seeding_time");

            this.initColumnsFunctions();

            document.getElementById("cardsSortColumn").replaceChildren(...this.columns.map(column => new Option(column.caption, column.name)));
        }

        initColumnsFunctions() {
            const getStateIconClasses = (state) => {
                let stateClass = "stateUnknown";
                // normalize states
                switch (state) {
                    case "forcedDL":
                    case "metaDL":
                    case "forcedMetaDL":
                    case "downloading":
                        stateClass = "stateDownloading";
                        break;
                    case "forcedUP":
                    case "uploading":
                        stateClass = "stateUploading";
                        break;
                    case "stalledUP":
                        stateClass = "stateStalledUP";
                        break;
                    case "stalledDL":
                        stateClass = "stateStalledDL";
                        break;
                    case "stoppedDL":
                        stateClass = "stateStoppedDL";
                        break;
                    case "stoppedUP":
                        stateClass = "stateStoppedUP";
                        break;
                    case "queuedDL":
                    case "queuedUP":
                        stateClass = "stateQueued";
                        break;
                    case "checkingDL":
                    case "checkingUP":
                    case "queuedForChecking":
                    case "checkingResumeData":
                        stateClass = "stateChecking";
                        break;
                    case "moving":
                        stateClass = "stateMoving";
                        break;
                    case "error":
                    case "unknown":
                    case "missingFiles":
                        stateClass = "stateError";
                        break;
                    default:
                        break; // do nothing
                }

                return `stateIcon ${stateClass}`;
            };

            const displaySize = function(td, row) {
                const size = window.qBittorrent.Misc.friendlyUnit(this.getRowValue(row), false);
                setCellText(td, size);
                td.title = size;
            };

            const displaySeeds = function(td, row) {
                const num_seeds = this.getRowValue(row, 0);
                const num_complete = this.getRowValue(row, 1);
                let value = num_seeds;
                if (num_complete !== -1)
                    value += ` (${num_complete})`;
                setCellText(td, value);
                td.title = value;
            };

            const compareSeeds = function(row1, row2) {
                const num_seeds1 = this.getRowValue(row1, 0);
                const num_complete1 = this.getRowValue(row1, 1);

                const num_seeds2 = this.getRowValue(row2, 0);
                const num_complete2 = this.getRowValue(row2, 1);

                const result = compareNumbers(num_complete1, num_complete2);
                if (result !== 0)
                    return result;
                return compareNumbers(num_seeds1, num_seeds2);
            };

            const displaySpeed = function(td, row) {
                const speed = window.qBittorrent.Misc.friendlyUnit(this.getRowValue(row), true);
                setCellText(td, speed);
                td.title = speed;
            };

            const displaySpeedOrInfinity = function(td, row) {
                const speed = this.getRowValue(row);
                const formattedSpeed = (speed === 0) ? "∞" : window.qBittorrent.Misc.friendlyUnit(speed, true);
                setCellText(td, formattedSpeed);
                td.title = formattedSpeed;
            };

            const displayRatio = function(td, row) {
                const ratio = this.getRowValue(row);
                const string = (ratio === -1) ? "∞" : window.qBittorrent.Misc.toFixedPointString(ratio, 2);
                setCellText(td, string);
                td.title = string;
            };

            const displayDate = function(td, row) {
                const date = toDateString(this.getRowValue(row));
                setCellText(td, date);
                td.title = date;
            };

            const displayInfohash = function(td, row) {
                const sourceInfohash = this.getRowValue(row);
                const infohash = (sourceInfohash !== "") ? sourceInfohash : "QBT_TR_JS(N/A)QBT_TR[CONTEXT=TransferListDelegate]";
                setCellText(td, infohash);
                td.title = infohash;
            };

            const displayYesNo = function(td, row) {
                const hasMetadata = row["full_data"].has_metadata;
                const value = this.getRowValue(row);
                const string = hasMetadata
                    ? (value
                        ? "QBT_TR_JS(Yes)QBT_TR[CONTEXT=PropertiesWidget]"
                        : "QBT_TR_JS(No)QBT_TR[CONTEXT=PropertiesWidget]")
                    : "QBT_TR_JS(N/A)QBT_TR[CONTEXT=PropertiesWidget]";
                setCellText(td, string);
                td.title = string;
            };

            // state_icon
            this.columns["state_icon"].updateTd = function(td, row) {
                const state = this.getRowValue(row);
                let div = td.firstElementChild;
                if (div === null) {
                    div = document.createElement("div");
                    td.append(div);
                }

                div.className = `${getStateIconClasses(state)} stateIconColumn`;
            };

            this.columns["state_icon"].onVisibilityChange = (columnName) => {
                // show state icon in name column only when standalone
                // state icon column is hidden
                this.updateColumn("name", true);
            };

            // name
            this.columns["name"].updateTd = function(td, row) {
                const name = this.getRowValue(row, 0);
                const state = this.getRowValue(row, 1);
                let span = td.firstElementChild;
                if (span === null) {
                    span = document.createElement("span");
                    td.append(span);
                }

                span.className = this.isStateIconShown() ? `${getStateIconClasses(state)}` : "";
                setCellText(span, name);
                td.title = name;
            };

            this.columns["name"].isStateIconShown = () => this.showsCards || !this.columns["state_icon"].isVisible();

            // status
            this.columns["status"].updateTd = function(td, row) {
                const state = this.getRowValue(row);
                if (!state)
                    return;

                let status;
                switch (state) {
                    case "downloading":
                        status = "QBT_TR_JS(Downloading)QBT_TR[CONTEXT=TransferListDelegate]";
                        break;
                    case "stalledDL":
                        status = "QBT_TR_JS(Stalled)QBT_TR[CONTEXT=TransferListDelegate]";
                        break;
                    case "metaDL":
                        status = "QBT_TR_JS(Downloading metadata)QBT_TR[CONTEXT=TransferListDelegate]";
                        break;
                    case "forcedMetaDL":
                        status = "QBT_TR_JS([F] Downloading metadata)QBT_TR[CONTEXT=TransferListDelegate]";
                        break;
                    case "forcedDL":
                        status = "QBT_TR_JS([F] Downloading)QBT_TR[CONTEXT=TransferListDelegate]";
                        break;
                    case "uploading":
                    case "stalledUP":
                        status = "QBT_TR_JS(Seeding)QBT_TR[CONTEXT=TransferListDelegate]";
                        break;
                    case "forcedUP":
                        status = "QBT_TR_JS([F] Seeding)QBT_TR[CONTEXT=TransferListDelegate]";
                        break;
                    case "queuedDL":
                    case "queuedUP":
                        status = "QBT_TR_JS(Queued)QBT_TR[CONTEXT=TransferListDelegate]";
                        break;
                    case "checkingDL":
                    case "checkingUP":
                        status = "QBT_TR_JS(Checking)QBT_TR[CONTEXT=TransferListDelegate]";
                        break;
                    case "queuedForChecking":
                        status = "QBT_TR_JS(Queued for checking)QBT_TR[CONTEXT=TransferListDelegate]";
                        break;
                    case "checkingResumeData":
                        status = "QBT_TR_JS(Checking resume data)QBT_TR[CONTEXT=TransferListDelegate]";
                        break;
                    case "stoppedDL":
                        status = "QBT_TR_JS(Stopped)QBT_TR[CONTEXT=TransferListDelegate]";
                        break;
                    case "stoppedUP":
                        status = "QBT_TR_JS(Completed)QBT_TR[CONTEXT=TransferListDelegate]";
                        break;
                    case "moving":
                        status = "QBT_TR_JS(Moving)QBT_TR[CONTEXT=TransferListDelegate]";
                        break;
                    case "missingFiles":
                        status = "QBT_TR_JS(Missing Files)QBT_TR[CONTEXT=TransferListDelegate]";
                        break;
                    case "error":
                        status = "QBT_TR_JS(Errored)QBT_TR[CONTEXT=TransferListDelegate]";
                        break;
                    default:
                        status = "QBT_TR_JS(Unknown)QBT_TR[CONTEXT=HttpServer]";
                }

                td.classList.toggle("torrentErrored", ((state === "error") || (state === "missingFiles")));
                setCellText(td, status);
                td.title = status;
            };

            this.columns["status"].compareRows = (row1, row2) => {
                return compareNumbers(row1.full_data._statusOrder, row2.full_data._statusOrder);
            };

            // priority
            this.columns["priority"].updateTd = function(td, row) {
                const queuePos = this.getRowValue(row);
                const formattedQueuePos = (queuePos < 1) ? "*" : queuePos;
                setCellText(td, formattedQueuePos);
                td.title = formattedQueuePos;
            };

            this.columns["priority"].compareRows = function(row1, row2) {
                let row1_val = this.getRowValue(row1);
                let row2_val = this.getRowValue(row2);
                if (row1_val < 1)
                    row1_val = 1000000;
                if (row2_val < 1)
                    row2_val = 1000000;
                return compareNumbers(row1_val, row2_val);
            };

            const nameCollator = new Intl.Collator(undefined, { numeric: true, sensitivity: "base" });
            const compareNames = function(row1, row2) {
                const row1Val = this.getRowValue(row1);
                const row2Val = this.getRowValue(row2);
                return nameCollator.compare(row1Val, row2Val);
            };

            // name, category, tags
            this.columns["name"].compareRows = compareNames;
            this.columns["category"].compareRows = compareNames;
            this.columns["tags"].compareRows = compareNames;

            // size, total_size
            this.columns["size"].updateTd = displaySize;
            this.columns["total_size"].updateTd = displaySize;

            // progress
            this.columns["progress"].updateTd = function(td, row) {
                const progress = this.getRowValue(row);
                const progressFormatted = window.qBittorrent.Misc.toFixedPointString((progress * 100), 1);

                const div = td.firstElementChild;
                if (div !== null) {
                    if (div.getValue() !== progressFormatted)
                        div.setValue(progressFormatted);
                }
                else {
                    td.append(new window.qBittorrent.ProgressBar.ProgressBar(progressFormatted));
                }
                if (screenQueries.phone.matches)
                    td.dataset.value = `${progressFormatted}%`;
            };
            this.columns["progress"].staticWidth = 100;

            // num_seeds
            this.columns["num_seeds"].updateTd = displaySeeds;
            this.columns["num_seeds"].compareRows = compareSeeds;

            // num_leechs
            this.columns["num_leechs"].updateTd = displaySeeds;
            this.columns["num_leechs"].compareRows = compareSeeds;

            // dlspeed, upspeed
            this.columns["dlspeed"].updateTd = displaySpeed;
            this.columns["upspeed"].updateTd = displaySpeed;

            // eta
            this.columns["eta"].updateTd = function(td, row) {
                const eta = window.qBittorrent.Misc.friendlyDuration(this.getRowValue(row), window.qBittorrent.Misc.MAX_ETA, window.qBittorrent.Misc.TIME_RESOLUTION.Seconds);
                setCellText(td, (screenQueries.phone.matches ? `${this.caption} ${eta}` : eta));
                td.title = eta;
            };

            // ratio
            this.columns["ratio"].updateTd = displayRatio;

            // popularity
            this.columns["popularity"].updateTd = displayRatio;

            // creation_date
            this.columns["creation_date"].updateTd = displayDate;

            // added on
            this.columns["added_on"].updateTd = displayDate;

            // completion_on
            this.columns["completion_on"].updateTd = displayDate;

            // tracker
            this.columns["tracker"].updateTd = function(td, row) {
                const value = this.getRowValue(row);
                const tracker = displayFullURLTrackerColumn ? value : window.qBittorrent.Misc.getHost(value);
                setCellText(td, tracker);
                td.title = value;
            };

            //  dl_limit, up_limit
            this.columns["dl_limit"].updateTd = displaySpeedOrInfinity;
            this.columns["up_limit"].updateTd = displaySpeedOrInfinity;

            // downloaded, uploaded, downloaded_session, uploaded_session, amount_left
            this.columns["downloaded"].updateTd = displaySize;
            this.columns["uploaded"].updateTd = displaySize;
            this.columns["downloaded_session"].updateTd = displaySize;
            this.columns["uploaded_session"].updateTd = displaySize;
            this.columns["amount_left"].updateTd = displaySize;

            // time active
            this.columns["time_active"].updateTd = function(td, row) {
                const activeTime = this.getRowValue(row, 0);
                const seedingTime = this.getRowValue(row, 1);
                const time = (seedingTime > 0)
                    ? ("QBT_TR_JS(%1 (seeded for %2))QBT_TR[CONTEXT=TransferListDelegate]"
                        .replace("%1", window.qBittorrent.Misc.friendlyDuration(activeTime))
                        .replace("%2", window.qBittorrent.Misc.friendlyDuration(seedingTime)))
                    : window.qBittorrent.Misc.friendlyDuration(activeTime);
                setCellText(td, time);
                td.title = time;
            };

            // completed
            this.columns["completed"].updateTd = displaySize;

            // max_ratio
            this.columns["max_ratio"].updateTd = displayRatio;

            // seen_complete
            this.columns["seen_complete"].updateTd = displayDate;

            // last_activity
            this.columns["last_activity"].updateTd = function(td, row) {
                const val = this.getRowValue(row);
                if (val < 1) {
                    setCellText(td, "∞");
                    td.title = "∞";
                }
                else {
                    const formattedVal = "QBT_TR_JS(%1 ago)QBT_TR[CONTEXT=TransferListDelegate]".replace("%1", window.qBittorrent.Misc.friendlyDuration((Date.now() / 1000) - val));
                    setCellText(td, formattedVal);
                    td.title = formattedVal;
                }
            };
            // the time since changes without the torrent's data changing
            this.columns["last_activity"].readsClock = true;

            // availability
            this.columns["availability"].updateTd = function(td, row) {
                const value = window.qBittorrent.Misc.toFixedPointString(this.getRowValue(row), 3);
                setCellText(td, value);
                td.title = value;
            };

            // infohash_v1, infohash_v2
            this.columns["infohash_v1"].updateTd = displayInfohash;
            this.columns["infohash_v2"].updateTd = displayInfohash;

            // reannounce
            this.columns["reannounce"].updateTd = function(td, row) {
                const time = window.qBittorrent.Misc.friendlyDuration(this.getRowValue(row));
                setCellText(td, time);
                td.title = time;
            };

            // private, super_seeding
            this.columns["private"].updateTd = displayYesNo;
            this.columns["super_seeding"].updateTd = displayYesNo;

            // auto_tmm
            this.columns["auto_tmm"].updateTd = function(td, row) {
                const string = (this.getRowValue(row) === true)
                    ? "QBT_TR_JS(Automatic)QBT_TR[CONTEXT=TransferListModel]"
                    : "QBT_TR_JS(Manual)QBT_TR[CONTEXT=TransferListModel]";
                td.textContent = string;
                td.title = string;
            };
        }

        applyFilter(row, filterName, category, tag, trackerHost, filterTerms) {
            const { state, upspeed, dlspeed } = row["full_data"];
            let inactive = false;

            switch (filterName) {
                case "downloading":
                    if ((state !== "downloading") && !state.includes("DL"))
                        return false;
                    break;
                case "seeding":
                    if ((state !== "uploading") && (state !== "forcedUP") && (state !== "stalledUP") && (state !== "queuedUP") && (state !== "checkingUP"))
                        return false;
                    break;
                case "completed":
                    if ((state !== "uploading") && !state.includes("UP"))
                        return false;
                    break;
                case "stopped":
                    if (!state.includes("stopped"))
                        return false;
                    break;
                case "running":
                    if (state.includes("stopped"))
                        return false;
                    break;
                case "stalled":
                    if ((state !== "stalledUP") && (state !== "stalledDL"))
                        return false;
                    break;
                case "stalled_uploading":
                    if (state !== "stalledUP")
                        return false;
                    break;
                case "stalled_downloading":
                    if (state !== "stalledDL")
                        return false;
                    break;
                case "inactive":
                    inactive = true;
                    // fallthrough
                case "active": {
                    const r = (upspeed > 0) || (dlspeed > 0);
                    if (r === inactive)
                        return false;
                    break;
                }
                case "checking":
                    if ((state !== "checkingUP") && (state !== "checkingDL") && (state !== "checkingResumeData"))
                        return false;
                    break;
                case "moving":
                    if (state !== "moving")
                        return false;
                    break;
                case "errored":
                    if ((state !== "error") && (state !== "unknown") && (state !== "missingFiles"))
                        return false;
                    break;
            }

            switch (category) {
                case CATEGORIES_ALL:
                    break; // do nothing

                case CATEGORIES_UNCATEGORIZED:
                    if (row["full_data"].category.length > 0)
                        return false;
                    break; // do nothing

                default: {
                    const selectedCategory = window.qBittorrent.Client.categoryMap.get(category);
                    if (selectedCategory !== undefined) {
                        const selectedCategoryName = `${category}/`;
                        const torrentCategoryName = `${row["full_data"].category}/`;
                        if (!torrentCategoryName.startsWith(selectedCategoryName))
                            return false;
                    }
                    break;
                }
            }

            switch (tag) {
                case TAGS_ALL:
                    break; // do nothing

                case TAGS_UNTAGGED:
                    if (row["full_data"].tags.length > 0)
                        return false;
                    break; // do nothing

                default: {
                    const tags = row["full_data"].tags.split(", ");
                    if (!tags.includes(tag))
                        return false;
                    break;
                }
            }

            switch (trackerHost) {
                case TRACKERS_ALL:
                    break; // do nothing

                case TRACKERS_ANNOUNCE_ERROR:
                    if (!row["full_data"]["has_other_announce_error"])
                        return false;
                    break;

                case TRACKERS_ERROR:
                    if (!row["full_data"]["has_tracker_error"])
                        return false;
                    break;

                case TRACKERS_TRACKERLESS:
                    if (row["full_data"].trackers_count > 0)
                        return false;
                    break;

                case TRACKERS_WARNING:
                    if (!row["full_data"]["has_tracker_warning"])
                        return false;
                    break;

                default: {
                    const trackerTorrentMap = trackerMap.get(trackerHost);
                    if (trackerTorrentMap !== undefined) {
                        let found = false;
                        for (const torrents of trackerTorrentMap.values()) {
                            if (torrents.has(row["full_data"].rowId)) {
                                found = true;
                                break;
                            }
                        }
                        if (!found)
                            return false;
                    }
                    break;
                }
            }

            if ((filterTerms !== undefined) && (filterTerms !== null)) {
                const filterBy = document.getElementById("torrentsFilterSelect").value;
                const textToSearch = row["full_data"][filterBy].toLowerCase();
                if (filterTerms instanceof RegExp) {
                    if (!filterTerms.test(textToSearch))
                        return false;
                }
                else {
                    if ((filterTerms.length > 0) && !window.qBittorrent.Misc.containsAllTerms(textToSearch, filterTerms))
                        return false;
                }
            }

            return true;
        }

        getFilteredTorrentsNumber(filterName, category, tag, tracker) {
            let cnt = 0;

            if (this.serverSideList) {
                const counts = this.windowCounts;
                // not known yet: not a number, so that nothing is taken for unused
                if (counts === null)
                    return Number.NaN;
                if (category === CATEGORIES_ALL)
                    return counts.tags[(tag === TAGS_UNTAGGED) ? "" : tag] ?? 0;
                if (category === CATEGORIES_UNCATEGORIZED)
                    return counts.categories[""] ?? 0;
                for (const [name, number] of Object.entries(counts.categories)) {
                    if ((name === category) || name.startsWith(`${category}/`))
                        cnt += number;
                }
                return cnt;
            }

            for (const row of this.rows.values()) {
                if (this.applyFilter(row, filterName, category, tag, tracker, null))
                    ++cnt;
            }
            return cnt;
        }

        getStatusFilterCounts(filterNames) {
            if (this.serverSideList)
                return new Map(filterNames.map((filterName) => [filterName, (this.windowCounts.status[filterName] ?? 0)]));

            // Map<state: String, [inactive group, active group]>
            const groups = new Map();
            for (const row of this.rows.values()) {
                const { state, upspeed, dlspeed } = row["full_data"];
                let stateGroups = groups.get(state);
                if (stateGroups === undefined) {
                    stateGroups = [null, null];
                    groups.set(state, stateGroups);
                }
                const active = ((upspeed > 0) || (dlspeed > 0)) ? 1 : 0;
                if (stateGroups[active] !== null)
                    ++stateGroups[active].count;
                else
                    stateGroups[active] = { row: row, count: 1 };
            }

            const counts = new Map();
            for (const filterName of filterNames) {
                let count = 0;
                for (const stateGroups of groups.values()) {
                    for (const group of stateGroups) {
                        if ((group !== null) && this.applyFilter(group.row, filterName, CATEGORIES_ALL, TAGS_ALL, TRACKERS_ALL, null))
                            count += group.count;
                    }
                }
                counts.set(filterName, count);
            }
            return counts;
        }

        getFilteredTorrentsHashes(filterName, category, tag, tracker) {
            if (this.serverSideList)
                return this.serverHashes();

            const rowsHashes = [];
            const useRegex = document.getElementById("torrentsFilterRegexBox").checked;
            const filterText = document.getElementById("torrentsFilterInput").value.trim().toLowerCase();
            let filterTerms;
            try {
                filterTerms = (filterText.length > 0)
                    ? (useRegex ? new RegExp(filterText) : filterText.split(" "))
                    : null;
            }
            catch (e) { // SyntaxError: Invalid regex pattern
                return rowsHashes;
            }

            for (const row of this.rows.values()) {
                if (this.applyFilter(row, filterName, category, tag, tracker, filterTerms))
                    rowsHashes.push(row["rowId"]);
            }

            return rowsHashes;
        }

        getFilteredAndSortedRows() {
            if (this.serverSideList) {
                const rows = new Array(this.windowTotal);
                for (const [i, row] of this.windowRows.entries())
                    rows[this.windowOffset + i] = row;
                return rows;
            }

            const filteredRows = [];

            const useRegex = document.getElementById("torrentsFilterRegexBox").checked;
            const filterText = document.getElementById("torrentsFilterInput").value.trim().toLowerCase();
            let filterTerms;
            try {
                filterTerms = (filterText.length > 0)
                    ? (useRegex ? new RegExp(filterText) : filterText.split(" "))
                    : null;
            }
            catch (e) { // SyntaxError: Invalid regex pattern
                return filteredRows;
            }

            for (const row of this.rows.values()) {
                if (this.applyFilter(row, selectedStatus, selectedCategory, selectedTag, selectedTracker, filterTerms))
                    filteredRows.push(row);
            }

            return this.sortRows(filteredRows);
        }

        setupCommonEvents() {
            super.setupCommonEvents();
            this.tableBody.addEventListener("change", (e) => {
                const { rowId } = e.target.closest("tr");
                if (e.target.checked)
                    this.selectRow(rowId);
                else
                    this.deselectRow(rowId);
            });
            this.tableBody.addEventListener("click", (e) => {
                const button = e.target.closest(".cardMenuButton");
                if (button !== null)
                    openContextMenu(button, e);
            });
            this.dynamicTableDiv.addEventListener("dblclick", (e) => {
                const tr = e.target.closest("tr");
                if ((tr === null) || (tr.rowId === undefined) || (e.target.closest(".cardCheckbox, .cardMenuButton") !== null))
                    return;

                this.deselectAll();
                this.selectRow(tr.rowId);
                const row = this.getRow(tr.rowId);
                const state = row["full_data"].state;

                const prefKey =
                    (state !== "uploading")
                    && (state !== "stoppedUP")
                    && (state !== "forcedUP")
                    && (state !== "stalledUP")
                    && (state !== "queuedUP")
                    && (state !== "checkingUP")
                    ? "dblclick_download"
                    : "dblclick_complete";

                if (clientData.get(prefKey) !== "1")
                    return true;

                if (state.includes("stopped"))
                    startFN();
                else
                    stopFN();
            });
        }

        setRowClass() {
            super.setRowClass();
            if (!this.showsCards)
                return;

            for (const tr of this.getTrs())
                tr.querySelector(".cardCheckbox > input").checked = tr.classList.contains("selected");

            const count = this.selectedRows.length;
            const selectAll = document.getElementById("selectAllCards");
            selectAll.checked = (count > 0) && (count === this.renderedRows.length);
            selectAll.indeterminate = (count > 0) && !selectAll.checked;
            setCellText(document.getElementById("selectedCardsCount"), ((count > 0) ? count : ""));
        }

        getCurrentTorrentID() {
            return this.getSelectedRowId();
        }

        onSelectedRowChanged() {
            ++this.selectionRequest;
            updatePropertiesPanel();
        }

        isStopped(hash) {
            const row = this.getRow(hash);
            if (row === undefined)
                return true;
            return this.isRowLoaded(hash) && row.full_data.state.includes("stopped");
        }
    }

    class TorrentPeersTable extends DynamicTable {
        initColumns() {
            this.newColumn("country", "", "QBT_TR_JS(Country/Region)QBT_TR[CONTEXT=PeerListWidget]", 22, true);
            this.newColumn("ip", "", "QBT_TR_JS(IP/Address)QBT_TR[CONTEXT=PeerListWidget]", 80, true);
            this.newColumn("port", "", "QBT_TR_JS(Port)QBT_TR[CONTEXT=PeerListWidget]", 35, true);
            this.newColumn("connection", "", "QBT_TR_JS(Connection)QBT_TR[CONTEXT=PeerListWidget]", 50, true);
            this.newColumn("flags", "", "QBT_TR_JS(Flags)QBT_TR[CONTEXT=PeerListWidget]", 50, true);
            this.newColumn("client", "", "QBT_TR_JS(Client)QBT_TR[CONTEXT=PeerListWidget]", 140, true);
            this.newColumn("peer_id_client", "", "QBT_TR_JS(Peer ID Client)QBT_TR[CONTEXT=PeerListWidget]", 60, false);
            this.newColumn("progress", "", "QBT_TR_JS(Progress)QBT_TR[CONTEXT=PeerListWidget]", 50, true);
            this.newColumn("dl_speed", "", "QBT_TR_JS(Down Speed)QBT_TR[CONTEXT=PeerListWidget]", 50, true);
            this.newColumn("up_speed", "", "QBT_TR_JS(Up Speed)QBT_TR[CONTEXT=PeerListWidget]", 50, true);
            this.newColumn("downloaded", "", "QBT_TR_JS(Downloaded)QBT_TR[CONTEXT=PeerListWidget]", 50, true);
            this.newColumn("uploaded", "", "QBT_TR_JS(Uploaded)QBT_TR[CONTEXT=PeerListWidget]", 50, true);
            this.newColumn("relevance", "", "QBT_TR_JS(Relevance)QBT_TR[CONTEXT=PeerListWidget]", 30, true);
            this.newColumn("contribution", "", "QBT_TR_JS(Contribution)QBT_TR[CONTEXT=PeerListWidget]", 30, true);
            this.newColumn("files", "", "QBT_TR_JS(Files)QBT_TR[CONTEXT=PeerListWidget]", 100, true);

            this.columns["country"].dataProperties.push("country_code");
            this.columns["ip"].dataProperties.push("host_name");
            this.columns["flags"].dataProperties.push("flags_desc");
            this.initColumnsFunctions();
        }

        initColumnsFunctions() {
            const displayProgress = function(td, row) {
                const progress = this.getRowValue(row);
                const progressFormatted = `${window.qBittorrent.Misc.toFixedPointString((progress * 100), 1)}%`;
                setCellText(td, progressFormatted);
                td.title = progressFormatted;
            };

            const displaySpeed = function(td, row) {
                const speed = this.getRowValue(row);
                const formattedSpeed = (speed === 0) ? "" : window.qBittorrent.Misc.friendlyUnit(speed, true);
                setCellText(td, formattedSpeed);
                td.title = formattedSpeed;
            };

            const displaySize = function(td, row) {
                const size = window.qBittorrent.Misc.friendlyUnit(this.getRowValue(row), false);
                setCellText(td, size);
                td.title = size;
            };

            // country
            this.columns["country"].updateTd = function(td, row) {
                const country = this.getRowValue(row, 0);
                const country_code = this.getRowValue(row, 1);

                let span = td.firstElementChild;
                if (span === null) {
                    span = document.createElement("span");
                    span.classList.add("flags");
                    td.append(span);
                }

                span.style.backgroundImage = `url('images/flags/${country_code || "xx"}.svg')`;
                setCellText(span, country);
                td.title = country;
            };

            // ip
            this.columns["ip"].updateTd = function(td, row) {
                const ip = this.getRowValue(row, 0);
                const hostname = this.getRowValue(row, 1);
                const displayValue = (hostname?.length > 0) ? hostname : ip;
                setCellText(td, displayValue);
                td.title = displayValue;
            };

            // flags
            this.columns["flags"].updateTd = function(td, row) {
                setCellText(td, this.getRowValue(row, 0));
                td.title = this.getRowValue(row, 1);
            };

            // progress
            this.columns["progress"].updateTd = displayProgress;

            // dl_speed, up_speed
            this.columns["dl_speed"].updateTd = displaySpeed;
            this.columns["up_speed"].updateTd = displaySpeed;

            // downloaded, uploaded
            this.columns["downloaded"].updateTd = displaySize;
            this.columns["uploaded"].updateTd = displaySize;

            // relevance
            this.columns["relevance"].updateTd = displayProgress;
            this.columns["relevance"].staticWidth = 100;

            // contribution
            this.columns["contribution"].updateTd = displayProgress;
            this.columns["contribution"].staticWidth = 100;

            // files
            this.columns["files"].updateTd = function(td, row) {
                const value = this.getRowValue(row, 0);
                setCellText(td, value.replace(/\n/g, ";"));
                td.title = value;
            };

        }
    }

    class SearchResultsTable extends DynamicTable {
        initColumns() {
            this.newColumn("fileName", "", "QBT_TR_JS(Name)QBT_TR[CONTEXT=SearchResultsTable]", 500, true);
            this.newColumn("fileSize", "", "QBT_TR_JS(Size)QBT_TR[CONTEXT=SearchResultsTable]", 100, true);
            this.newColumn("nbSeeders", "", "QBT_TR_JS(Seeders)QBT_TR[CONTEXT=SearchResultsTable]", 100, true);
            this.newColumn("nbLeechers", "", "QBT_TR_JS(Leechers)QBT_TR[CONTEXT=SearchResultsTable]", 100, true);
            this.newColumn("engineFullName", "", "QBT_TR_JS(Engine)QBT_TR[CONTEXT=SearchResultsTable]", 100, true);
            this.newColumn("siteUrl", "", "QBT_TR_JS(Engine URL)QBT_TR[CONTEXT=SearchResultsTable]", 250, true);
            this.newColumn("pubDate", "", "QBT_TR_JS(Published On)QBT_TR[CONTEXT=SearchResultsTable]", 200, true);

            this.initColumnsFunctions();
        }

        initColumnsFunctions() {
            const displaySize = function(td, row) {
                const size = window.qBittorrent.Misc.friendlyUnit(this.getRowValue(row), false);
                setCellText(td, size);
                td.title = size;
            };

            const displayNum = function(td, row) {
                const value = this.getRowValue(row);
                const formattedValue = (value === "-1") ? "Unknown" : value;
                setCellText(td, formattedValue);
                td.title = formattedValue;
            };

            const displayDate = function(td, row) {
                const date = toDateString(this.getRowValue(row));
                setCellText(td, date);
                td.title = date;
            };

            this.columns["fileSize"].updateTd = displaySize;
            this.columns["nbSeeders"].updateTd = displayNum;
            this.columns["nbLeechers"].updateTd = displayNum;
            this.columns["pubDate"].updateTd = displayDate;
        }

        getFilteredAndSortedRows() {
            const getSizeFilters = () => {
                let minSize = (window.qBittorrent.Search.searchSizeFilter.min > 0) ? (window.qBittorrent.Search.searchSizeFilter.min * Math.pow(1024, window.qBittorrent.Search.searchSizeFilter.minUnit)) : 0;
                let maxSize = (window.qBittorrent.Search.searchSizeFilter.max > 0) ? (window.qBittorrent.Search.searchSizeFilter.max * Math.pow(1024, window.qBittorrent.Search.searchSizeFilter.maxUnit)) : 0;

                if ((minSize > maxSize) && (maxSize > 0)) {
                    const tmp = minSize;
                    minSize = maxSize;
                    maxSize = tmp;
                }

                return {
                    min: minSize,
                    max: maxSize
                };
            };

            const getSeedsFilters = () => {
                let minSeeds = (window.qBittorrent.Search.searchSeedsFilter.min > 0) ? window.qBittorrent.Search.searchSeedsFilter.min : 0;
                let maxSeeds = (window.qBittorrent.Search.searchSeedsFilter.max > 0) ? window.qBittorrent.Search.searchSeedsFilter.max : 0;

                if ((minSeeds > maxSeeds) && (maxSeeds > 0)) {
                    const tmp = minSeeds;
                    minSeeds = maxSeeds;
                    maxSeeds = tmp;
                }

                return {
                    min: minSeeds,
                    max: maxSeeds
                };
            };

            let filteredRows = [];
            const searchTerms = window.qBittorrent.Search.searchText.pattern.toLowerCase().split(" ");
            const filterTerms = window.qBittorrent.Search.searchText.filterPattern.toLowerCase().split(" ");
            const sizeFilters = getSizeFilters();
            const seedsFilters = getSeedsFilters();
            const searchInTorrentName = document.getElementById("searchInTorrentName").value === "names";

            if (searchInTorrentName || (filterTerms.length > 0) || (window.qBittorrent.Search.searchSizeFilter.min > 0) || (window.qBittorrent.Search.searchSizeFilter.max > 0)) {
                for (const row of this.getRowValues()) {

                    if (searchInTorrentName && !window.qBittorrent.Misc.containsAllTerms(row.full_data.fileName, searchTerms))
                        continue;
                    if ((filterTerms.length > 0) && !window.qBittorrent.Misc.containsAllTerms(row.full_data.fileName, filterTerms))
                        continue;
                    if ((sizeFilters.min > 0) && (row.full_data.fileSize < sizeFilters.min))
                        continue;
                    if ((sizeFilters.max > 0) && (row.full_data.fileSize > sizeFilters.max))
                        continue;
                    if ((seedsFilters.min > 0) && (row.full_data.nbSeeders < seedsFilters.min))
                        continue;
                    if ((seedsFilters.max > 0) && (row.full_data.nbSeeders > seedsFilters.max))
                        continue;

                    filteredRows.push(row);
                }
            }
            else {
                filteredRows = [...this.getRowValues()];
            }

            return this.sortRows(filteredRows);
        }
    }

    class SearchPluginsTable extends DynamicTable {
        initColumns() {
            this.newColumn("fullName", "", "QBT_TR_JS(Name)QBT_TR[CONTEXT=SearchPluginsTable]", 175, true);
            this.newColumn("version", "", "QBT_TR_JS(Version)QBT_TR[CONTEXT=SearchPluginsTable]", 100, true);
            this.newColumn("url", "", "QBT_TR_JS(URL)QBT_TR[CONTEXT=SearchPluginsTable]", 175, true);
            this.newColumn("enabled", "", "QBT_TR_JS(Enabled)QBT_TR[CONTEXT=SearchPluginsTable]", 100, true);

            this.initColumnsFunctions();
        }

        initColumnsFunctions() {
            this.columns["enabled"].updateTd = function(td, row) {
                const value = this.getRowValue(row);
                if (value) {
                    setCellText(td, "QBT_TR_JS(Yes)QBT_TR[CONTEXT=SearchPluginsTable]");
                    td.title = "QBT_TR_JS(Yes)QBT_TR[CONTEXT=SearchPluginsTable]";
                    td.closest("tr").classList.add("green");
                    td.closest("tr").classList.remove("red");
                }
                else {
                    setCellText(td, "QBT_TR_JS(No)QBT_TR[CONTEXT=SearchPluginsTable]");
                    td.title = "QBT_TR_JS(No)QBT_TR[CONTEXT=SearchPluginsTable]";
                    td.closest("tr").classList.add("red");
                    td.closest("tr").classList.remove("green");
                }
            };
        }
    }

    class TorrentTrackersTable extends DynamicTable {
        collapseState = new Map(); // { rowId: String, isCollapsed: bool }

        isTrackerCollapsed(id) {
            return this.collapseState.get(id) ?? true;
        }

        toggleTrackerCollapsed(id) {
            this.collapseState.set(id, !this.isTrackerCollapsed(id));
        }

        clearCollapseState() {
            this.collapseState.clear();
        }

        initColumns() {
            const isPhone = window.qBittorrent.Screen.queries.phone.matches;
            this.newColumn("url", "", "QBT_TR_JS(URL/Announce Endpoint)QBT_TR[CONTEXT=TrackerListWidget]", (isPhone ? 150 : 250), true);
            this.newColumn("tier", "", "QBT_TR_JS(Tier)QBT_TR[CONTEXT=TrackerListWidget]", 35, !isPhone);
            this.newColumn("btVersion", "", "QBT_TR_JS(BT Protocol)QBT_TR[CONTEXT=TrackerListWidget]", 35, !isPhone);
            this.newColumn("status", "", "QBT_TR_JS(Status)QBT_TR[CONTEXT=TrackerListWidget]", (isPhone ? 80 : 125), true);
            this.newColumn("peers", "", "QBT_TR_JS(Peers)QBT_TR[CONTEXT=TrackerListWidget]", 75, !isPhone);
            this.newColumn("seeds", "", "QBT_TR_JS(Seeds)QBT_TR[CONTEXT=TrackerListWidget]", 75, !isPhone);
            this.newColumn("leeches", "", "QBT_TR_JS(Leeches)QBT_TR[CONTEXT=TrackerListWidget]", 75, !isPhone);
            this.newColumn("downloaded", "", "QBT_TR_JS(Times Downloaded)QBT_TR[CONTEXT=TrackerListWidget]", 100, !isPhone);
            this.newColumn("message", "", "QBT_TR_JS(Message)QBT_TR[CONTEXT=TrackerListWidget]", 250, true);
            this.newColumn("nextAnnounce", "", "QBT_TR_JS(Next Announce)QBT_TR[CONTEXT=TrackerListWidget]", 150, !isPhone);
            this.newColumn("minAnnounce", "", "QBT_TR_JS(Min Announce)QBT_TR[CONTEXT=TrackerListWidget]", 150, !isPhone);

            this.initColumnsFunctions();
        }

        initColumnsFunctions() {
            const naturalSort = function(row1, row2) {
                if (!row1.full_data._sortable || !row2.full_data._sortable)
                    return 0;

                const value1 = this.getRowValue(row1);
                const value2 = this.getRowValue(row2);
                return window.qBittorrent.Misc.naturalSortCollator.compare(value1, value2);
            };

            this.columns["url"].updateTd = (td, row) => {
                const id = row.rowId;
                const data = row.full_data;

                let collapseIcon = td.firstElementChild;
                if (collapseIcon === null) {
                    collapseIcon = document.createElement("img");
                    collapseIcon.src = "images/go-down.svg";
                    collapseIcon.className = "filesTableCollapseIcon";
                    collapseIcon.addEventListener("click", (e) => {
                        const id = collapseIcon.dataset.id;
                        this.toggleTrackerCollapsed(id);
                        this.rerender();
                    });
                    td.append(collapseIcon);
                }
                if (data._isTracker) {
                    collapseIcon.style.display = "inline";
                    collapseIcon.style.visibility = data._hasEndpoints ? "visible" : "hidden";
                    collapseIcon.dataset.id = id;
                    collapseIcon.classList.toggle("rotate", this.isTrackerCollapsed(id));
                }
                else {
                    collapseIcon.style.display = "none";
                }

                let span = td.children[1];
                if (span === undefined) {
                    span = document.createElement("span");
                    td.append(span);
                }
                span.id = `trackersTableTrackerUrl${id}`;
                setCellText(span, data.url);
                span.style.marginLeft = data._isTracker ? "0" : "20px";
            };

            this.columns["url"].compareRows = naturalSort;
            this.columns["status"].compareRows = naturalSort;
            this.columns["message"].compareRows = naturalSort;

            const sortNumbers = function(row1, row2) {
                if (!row1.full_data._sortable || !row2.full_data._sortable)
                    return 0;

                const value1 = this.getRowValue(row1);
                const value2 = this.getRowValue(row2);
                if (value1 === "")
                    return -1;
                if (value2 === "")
                    return 1;
                return compareNumbers(value1, value2);
            };

            this.columns["tier"].compareRows = sortNumbers;

            const sortMixed = function(row1, row2) {
                if (!row1.full_data._sortable || !row2.full_data._sortable)
                    return 0;

                const value1 = this.getRowValue(row1);
                const value2 = this.getRowValue(row2);
                if (value1 === "QBT_TR_JS(N/A)QBT_TR[CONTEXT=TrackerListWidget]")
                    return -1;
                if (value2 === "QBT_TR_JS(N/A)QBT_TR[CONTEXT=TrackerListWidget]")
                    return 1;
                return compareNumbers(value1, value2);
            };

            this.columns["peers"].compareRows = sortMixed;
            this.columns["seeds"].compareRows = sortMixed;
            this.columns["leeches"].compareRows = sortMixed;
            this.columns["downloaded"].compareRows = sortMixed;

            this.columns["status"].updateTd = function(td, row) {
                let statusClass = "trackerUnknown";
                const status = this.getRowValue(row);
                switch (status) {
                    case "QBT_TR_JS(Disabled)QBT_TR[CONTEXT=TrackerListWidget]":
                    case "QBT_TR_JS(Disabled for this torrent)QBT_TR[CONTEXT=TrackerListWidget]":
                        statusClass = "trackerDisabled";
                        break;
                    case "QBT_TR_JS(Not contacted yet)QBT_TR[CONTEXT=TrackerListWidget]":
                        statusClass = "trackerNotContacted";
                        break;
                    case "QBT_TR_JS(Working)QBT_TR[CONTEXT=TrackerListWidget]":
                        statusClass = "trackerWorking";
                        break;
                    case "QBT_TR_JS(Updating...)QBT_TR[CONTEXT=TrackerListWidget]":
                        statusClass = "trackerUpdating";
                        break;
                    case "QBT_TR_JS(Not working)QBT_TR[CONTEXT=TrackerListWidget]":
                    case "QBT_TR_JS(Tracker error)QBT_TR[CONTEXT=TrackerListWidget]":
                    case "QBT_TR_JS(Unreachable)QBT_TR[CONTEXT=TrackerListWidget]":
                        statusClass = "trackerNotWorking";
                        break;
                }

                for (const c of [...td.classList]) {
                    if (c.startsWith("tracker"))
                        td.classList.remove(c);
                }
                td.classList.add(statusClass);
                setCellText(td, status);
                td.title = status;
            };

            const friendlyDuration = function(td, row) {
                const value = this.getRowValue(row) ?? 0;
                const seconds = Math.max(value - (Date.now() / 1000), 0);
                const duration = window.qBittorrent.Misc.friendlyDuration(seconds, window.qBittorrent.Misc.MAX_ETA);
                setCellText(td, duration);
                td.title = duration;
            };

            this.columns["nextAnnounce"].updateTd = friendlyDuration;
            this.columns["minAnnounce"].updateTd = friendlyDuration;
        }

        getFilteredAndSortedRows() {
            const trackers = [];
            const trakcerEndpoints = new Map();

            for (const row of this.getRowValues()) {
                const tracker = row.full_data._tracker;
                if (tracker) {
                    if (this.isTrackerCollapsed(tracker))
                        continue;
                    const endpoints = trakcerEndpoints.get(tracker);
                    if (endpoints === undefined)
                        trakcerEndpoints.set(tracker, [row]);
                    else
                        endpoints.push(row);
                }
                else {
                    trackers.push(row);
                }
            }

            const sortRows = this.rowComparator();

            const result = [];
            for (const tracker of trackers.sort(sortRows)) {
                result.push(tracker);
                const endpoints = trakcerEndpoints.get(tracker.rowId) || [];
                result.push(...endpoints.sort(sortRows));
            }

            return result;
        }

        setupCommonEvents() {
            super.setupCommonEvents();
            this.dynamicTableDiv.addEventListener("dblclick", (e) => {
                const tr = e.target.closest("tr");
                if (!tr || (tr.rowId.startsWith("** [") || tr.rowId.startsWith("endpoint|")))
                    return;

                window.qBittorrent.PropTrackers.editTracker(tr);
            });
        }
    }

    class TorrentFilesTable extends DynamicTable {
        filterTerms = [];
        prevFilterTerms = [];
        prevRowsString = null;
        prevFilteredRows = [];
        prevSortedColumn = null;
        prevReverseSort = null;
        fileTree = new window.qBittorrent.FileTree.FileTree();
        supportCollapsing = true;
        collapseState = new Map();
        fileNameColumn = "name";
        headerCheckboxClickHandler = null;
        headerCheckboxId = "tristateCb";

        updateHeaderCheckbox() {
            const checkbox = document.getElementById(this.headerCheckboxId);
            if (checkbox === null)
                return;

            if (this.getRowSize() === 0)
                return;

            const TriState = window.qBittorrent.FileTree.TriState;
            if (this.isAllCheckboxesChecked()) {
                checkbox.state = TriState.Checked;
                checkbox.indeterminate = false;
                checkbox.checked = true;
            }
            else if (this.isAllCheckboxesUnchecked()) {
                checkbox.state = TriState.Unchecked;
                checkbox.indeterminate = false;
                checkbox.checked = false;
            }
            else {
                checkbox.state = TriState.Partial;
                checkbox.indeterminate = true;
            }
        }

        injectHeaderCheckbox() {
            document.getElementById(this.headerCheckboxId)?.remove();

            if (!this.headerCheckboxClickHandler)
                return;

            const checkboxTH = document.querySelector(`#${this.dynamicTableFixedHeaderDivId} .column_checked`);
            if (checkboxTH === null)
                return;

            const checkbox = document.createElement("input");
            checkbox.type = "checkbox";
            checkbox.id = this.headerCheckboxId;
            checkbox.addEventListener("click", (event) => this.headerCheckboxClickHandler(event));
            checkboxTH.appendChild(checkbox);

            this.updateHeaderCheckbox();
        }

        updateTableHeaders() {
            super.updateTableHeaders();
            this.injectHeaderCheckbox();
        }

        isCollapsed(id) {
            if (!this.supportCollapsing)
                return false;
            return this.collapseState.get(id)?.collapsed ?? false;
        }

        expandNode(id) {
            if (!this.supportCollapsing)
                return;

            const state = this.collapseState.get(id);
            if (state !== undefined)
                state.collapsed = false;
        }

        collapseNode(id) {
            if (!this.supportCollapsing)
                return;

            const state = this.collapseState.get(id);
            if (state !== undefined)
                state.collapsed = true;
        }

        expandAllNodes() {
            if (!this.supportCollapsing)
                return;

            for (const [key, _] of this.collapseState)
                this.expandNode(key);

            this.rerender();
        }

        collapseAllNodes() {
            if (!this.supportCollapsing)
                return;

            for (const [key, state] of this.collapseState) {
                // collapse all nodes except root
                if (state.depth >= 1)
                    this.collapseNode(key);
            }

            this.rerender();
        }

        clear() {
            super.clear();
            this.collapseState.clear();
        }

        expandFolder(id) {
            if (!this.supportCollapsing)
                return;

            const node = this.getNode(id);
            if (node.isFolder) {
                this.expandNode(node.rowId);
                this.rerender();
            }
        }

        collapseFolder(id) {
            if (!this.supportCollapsing)
                return;

            const node = this.getNode(id);
            if (node.isFolder && !this.isCollapsed(node.rowId)) {
                this.collapseNode(node.rowId);
                this.rerender();
                return;
            }

            // when node is already collapsed or is a file, select parent
            const parent = node.root;
            if ((parent === null) || (parent.rowId === null))
                return;

            const parentRowId = parent.rowId.toString();
            this.focusedRowId = parentRowId;
            this.deselectAll();
            this.selectRow(parentRowId);
            this.getTrByRowId(parentRowId)?.focus({ preventScroll: true });
        }

        isAllCheckboxesChecked() {
            return this.fileTree.toArray().every((node) => node.checked === window.qBittorrent.FileTree.TriState.Checked);
        }

        isAllCheckboxesUnchecked() {
            return this.fileTree.toArray().every((node) => node.checked !== window.qBittorrent.FileTree.TriState.Checked);
        }

        populateTable(root) {
            this.fileTree.setRoot(root);
            for (const node of root.children)
                this.#addNodeToTable(node, 0, root);
        }

        #addNodeToTable(node, depth, parent) {
            node.depth = depth;
            node.parent = parent;

            if (node.isFolder && this.supportCollapsing && !this.collapseState.has(node.rowId))
                this.collapseState.set(node.rowId, { depth: depth, collapsed: false });

            this.updateRowData({
                rowId: node.rowId,
            });

            for (const child of node.children)
                this.#addNodeToTable(child, depth + 1, node);
        }

        getFileTreeArray() {
            return this.fileTree.toArray();
        }

        getRoot() {
            return this.fileTree.getRoot();
        }

        getNode(rowId) {
            return this.fileTree.getNode(rowId);
        }

        getRow(node) {
            const rowId = this.fileTree.getRowId(node).toString();
            return this.rows.get(rowId);
        }

        getRowFileId(rowId) {
            const node = this.getNode(rowId);
            return node.fileId;
        }

        getRowData(row, fullUpdate) {
            return this.getNode(row.rowId);
        }

        calculateRemaining() {
            this.fileTree.getRoot().calculateRemaining();
        }

        initColumns() {
            this.newColumn("checked", "", "", 50, true);
            this.newColumn("name", "", "QBT_TR_JS(Name)QBT_TR[CONTEXT=TrackerListWidget]", 300, true);
            this.newColumn("size", "", "QBT_TR_JS(Total Size)QBT_TR[CONTEXT=TrackerListWidget]", 75, true);
            this.newColumn("progress", "", "QBT_TR_JS(Progress)QBT_TR[CONTEXT=TrackerListWidget]", 100, true);
            this.newColumn("priority", "", "QBT_TR_JS(Download Priority)QBT_TR[CONTEXT=TrackerListWidget]", 150, true);
            this.newColumn("remaining", "", "QBT_TR_JS(Remaining)QBT_TR[CONTEXT=TrackerListWidget]", 75, true);
            this.newColumn("availability", "", "QBT_TR_JS(Availability)QBT_TR[CONTEXT=TrackerListWidget]", 75, true);

            this.initColumnsFunctions();
        }

        initColumnsFunctions() {
            const that = this;

            const displaySize = function(td, row) {
                const size = window.qBittorrent.Misc.friendlyUnit(this.getRowValue(row), false);
                setCellText(td, size);
                td.title = size;
            };

            const displayPercentage = function(td, row) {
                const value = window.qBittorrent.Misc.friendlyPercentage(this.getRowValue(row));
                setCellText(td, value);
                td.title = value;
            };

            // checked
            this.columns["checked"].updateTd = function(td, row) {
                const id = row.rowId;
                const value = this.getRowValue(row);
                const fileId = that.getRowFileId(id);

                if (td.firstElementChild === null) {
                    const treeImg = document.createElement("img");
                    treeImg.src = "images/L.svg";
                    treeImg.className = "treeLine";
                    td.append(treeImg);
                }

                const downloadCheckbox = td.children[1];
                if (downloadCheckbox === undefined)
                    td.append(window.qBittorrent.TorrentContent.createDownloadCheckbox(id, fileId, value));
                else
                    window.qBittorrent.TorrentContent.updateDownloadCheckbox(downloadCheckbox, id, fileId, value);

            };
            this.columns["checked"].staticWidth = 50;

            // name
            this.columns["name"].updateTd = function(td, row) {
                const id = row.rowId;
                const fileNameId = `filesTablefileName${id}`;
                const node = that.getNode(id);
                const value = this.getRowValue(row);

                let collapseIcon = td.firstElementChild;
                if (collapseIcon === null) {
                    collapseIcon = document.createElement("img");
                    collapseIcon.src = "images/go-down.svg";
                    collapseIcon.className = "filesTableCollapseIcon";
                    collapseIcon.addEventListener("click", (e) => {
                        const id = collapseIcon.dataset.id;
                        const node = that.getNode(id);
                        if (node !== null) {
                            if (that.isCollapsed(node.rowId))
                                that.expandNode(node.rowId);
                            else
                                that.collapseNode(node.rowId);
                            that.rerender();
                        }
                    });
                    td.append(collapseIcon);
                }
                if (node.isFolder) {
                    collapseIcon.style.marginLeft = `${node.depth * 20}px`;
                    collapseIcon.style.display = "inline";
                    collapseIcon.dataset.id = id;
                    collapseIcon.classList.toggle("rotate", that.isCollapsed(node.rowId));
                }
                else {
                    collapseIcon.style.display = "none";
                }

                let dirImg = td.children[1];
                if (dirImg === undefined) {
                    dirImg = document.createElement("img");
                    dirImg.src = "images/directory.svg";
                    dirImg.style.height = "18px";
                    dirImg.style.width = "18px";
                    dirImg.style.marginRight = "5px";
                    dirImg.style.verticalAlign = "top";
                    td.append(dirImg);
                }
                dirImg.style.display = node.isFolder ? "inline" : "none";

                let span = td.children[2];
                if (span === undefined) {
                    span = document.createElement("span");
                    td.append(span);
                }
                span.id = fileNameId;
                span.textContent = value;
                span.style.marginLeft = node.isFolder ? "0" : `${(node.depth + 1) * 20}px`;
            };
            this.columns["name"].calculateBuffer = (rowId) => {
                const node = that.getNode(rowId);
                // folders add 20px for folder icon and 15px for collapse icon
                const folderBuffer = node.isFolder ? 35 : 0;
                return (node.depth * 20) + folderBuffer;
            };

            // size
            this.columns["size"].updateTd = displaySize;

            // progress
            if (this.columns["progress"] !== undefined) {
                this.columns["progress"].updateTd = function(td, row) {
                    const value = Number(this.getRowValue(row));

                    const progressBar = td.firstElementChild;
                    if (progressBar === null)
                        td.append(new window.qBittorrent.ProgressBar.ProgressBar(value));
                    else
                        progressBar.setValue(value);
                };
                this.columns["progress"].staticWidth = 100;
            }

            // priority
            this.columns["priority"].updateTd = function(td, row) {
                const id = row.rowId;
                const value = this.getRowValue(row);
                const fileId = that.getRowFileId(id);

                const priorityCombo = td.firstElementChild;
                if (priorityCombo === null)
                    td.append(window.qBittorrent.TorrentContent.createPriorityCombo(id, fileId, value));
                else
                    window.qBittorrent.TorrentContent.updatePriorityCombo(priorityCombo, id, fileId, value);
            };
            this.columns["priority"].staticWidth = 140;

            // remaining, availability
            if (this.columns["remaining"] !== undefined)
                this.columns["remaining"].updateTd = displaySize;
            if (this.columns["availability"] !== undefined)
                this.columns["availability"].updateTd = displayPercentage;

            for (const column of this.columns) {
                column["getRowValue"] = function(row, pos = 0) {
                    const node = that.getNode(row.rowId);
                    return node[this.dataProperties[pos]];
                };
            }
        }

        #sortNodesByColumn(root, column) {
            const isColumnName = (column.name === this.fileNameColumn);
            const compareRows = this.rowComparator();

            const stack = [root];
            while (stack.length > 0) {
                const node = stack.pop();

                node.children.sort((node1, node2) => {
                    // list folders before files when sorting by name
                    if (isColumnName) {
                        if (node1.isFolder && !node2.isFolder)
                            return -1;
                        if (!node1.isFolder && node2.isFolder)
                            return 1;
                    }

                    return compareRows(node1, node2);
                });

                stack.push(...node.children);
            }
        }

        #filterNodes(root, filterTerms) {
            const ret = [];
            const stack = [root];

            while (stack.length > 0) {
                const node = stack.at(-1);

                if (node.isFolder && !this.isCollapsed(node.rowId)) {
                    if (node._visited === undefined) {
                        node._visited = true;
                        stack.push(...node.children);
                        continue;
                    }

                    // ready to check results from children at this point

                    if (node._hasChildrenAdded || window.qBittorrent.Misc.containsAllTerms(node.name, filterTerms)) {
                        ret.push(this.getRow(node));
                        delete node._hasChildrenAdded;

                        // propagate up
                        const parent = node.root;
                        if (parent !== undefined)
                            parent._hasChildrenAdded = true;
                    }

                    delete node._visited;
                }
                else {
                    if (window.qBittorrent.Misc.containsAllTerms(node[this.fileNameColumn], filterTerms)) {
                        ret.push(this.getRow(node));

                        const parent = node.root;
                        if (parent !== undefined)
                            parent._hasChildrenAdded = true;
                    }
                }

                stack.pop();
            }

            ret.reverse();
            return ret;
        }

        setFilter(text) {
            const filterTerms = text.trim().toLowerCase().split(" ");
            if ((filterTerms.length === 1) && (filterTerms[0] === ""))
                this.filterTerms = [];
            else
                this.filterTerms = filterTerms;
        }

        generateRowsSignature() {
            const rowsData = [];
            for (const { rowId } of this.getRowValues()) {
                const node = this.getNode(rowId);
                rowsData.push({ ...node.serialize(), collapsed: this.isCollapsed(node.rowId) });
            }
            return JSON.stringify(rowsData);
        }

        getFilteredAndSortedRows() {
            const root = this.getRoot();
            if (root === null)
                return [];

            const hasRowsChanged = function(rowsString, prevRowsStringString) {
                const rowsChanged = (rowsString !== prevRowsStringString);
                const isFilterTermsChanged = this.filterTerms.reduce((acc, term, index) => {
                    return (acc || (term !== this.prevFilterTerms[index]));
                }, false);
                const isFilterChanged = ((this.filterTerms.length !== this.prevFilterTerms.length)
                    || ((this.filterTerms.length > 0) && isFilterTermsChanged));
                const isSortedColumnChanged = (this.prevSortedColumn !== this.sortedColumn);
                const isReverseSortChanged = (this.prevReverseSort !== this.reverseSort);
                const isSecondarySortChanged = (this.prevSecondarySortedColumn !== this.secondarySortedColumn)
                    || (this.prevSecondaryReverseSort !== this.secondaryReverseSort);

                return (rowsChanged || isFilterChanged || isSortedColumnChanged || isReverseSortChanged || isSecondarySortChanged);
            }.bind(this);

            const rowsString = this.generateRowsSignature();
            if (!hasRowsChanged(rowsString, this.prevRowsString))
                return this.prevFilteredRows;

            // sort, then filter
            this.#sortNodesByColumn(root, this.columns[this.sortedColumn]);
            const rows = root.children.flatMap(node => this.#filterNodes(node, this.filterTerms));

            this.prevFilterTerms = this.filterTerms;
            this.prevRowsString = rowsString;
            this.prevFilteredRows = rows;
            this.prevSortedColumn = this.sortedColumn;
            this.prevReverseSort = this.reverseSort;
            this.prevSecondarySortedColumn = this.secondarySortedColumn;
            this.prevSecondaryReverseSort = this.secondaryReverseSort;
            return rows;
        }

        setupCommonEvents() {
            super.setupCommonEvents();
            this.dynamicTableDiv.addEventListener("keydown", (e) => {
                const tr = e.target.closest("tr");
                if ((tr === null) || (tr.rowId === undefined))
                    return;

                switch (e.key) {
                    case "ArrowLeft":
                        e.preventDefault();
                        this.collapseFolder(this.focusedRowId);
                        break;
                    case "ArrowRight":
                        e.preventDefault();
                        this.expandFolder(this.focusedRowId);
                        break;
                }
            });
        }
    }

    class BulkRenameTorrentFilesTable extends TorrentFilesTable {
        prevCheckboxNum = null;
        supportCollapsing = false;
        fileNameColumn = "original";
        headerCheckboxId = "rootMultiRename_cb";

        getSelectedRows() {
            const TriState = window.qBittorrent.FileTree.TriState;
            const nodes = this.fileTree.toArray();
            window.qBittorrent.Misc.filterInPlace(nodes, (node => node.checked === TriState.Checked));
            return nodes;
        }

        initColumns() {
            // Blocks saving header width (because window width isn't saved)
            localPreferences.remove(`column_checked_width_${this.dynamicTableDivId}`);
            localPreferences.remove(`column_original_width_${this.dynamicTableDivId}`);
            localPreferences.remove(`column_renamed_width_${this.dynamicTableDivId}`);
            this.newColumn("checked", "", "", 50, true);
            this.newColumn("original", "", "QBT_TR_JS(Original)QBT_TR[CONTEXT=TrackerListWidget]", 270, true);
            this.newColumn("renamed", "", "QBT_TR_JS(Renamed)QBT_TR[CONTEXT=TrackerListWidget]", 220, true);

            this.initColumnsFunctions();
        }

        /**
         * Toggles the global checkbox and all checkboxes underneath
         */
        toggleHeaderCheckbox() {
            const TriState = window.qBittorrent.FileTree.TriState;
            const checkbox = document.getElementById(this.headerCheckboxId);
            const isChecked = checkbox.checked || checkbox.indeterminate;

            for (const cb of document.querySelectorAll("input.RenamingCB")) {
                cb.indeterminate = false;
                if (isChecked) {
                    cb.checked = true;
                    cb.state = TriState.Checked;
                }
                else {
                    cb.checked = false;
                    cb.state = TriState.Unchecked;
                }
            }

            const nodes = this.fileTree.toArray();
            for (const node of nodes)
                node.checked = isChecked ? TriState.Checked : TriState.Unchecked;

            this.updateHeaderCheckbox();
        }

        toggleNodeTreeCheckbox(rowId, checkState) {
            const TriState = window.qBittorrent.FileTree.TriState;
            const node = this.getNode(rowId);
            node.checked = checkState;
            const checkbox = document.getElementById(`cbRename${rowId}`);
            checkbox.checked = node.checked === TriState.Checked;
            checkbox.state = checkbox.checked ? TriState.Checked : TriState.Unchecked;

            for (let i = 0; i < node.children.length; ++i)
                this.toggleNodeTreeCheckbox(node.children[i].rowId, checkState);
        }

        initColumnsFunctions() {
            const that = this;
            const TriState = window.qBittorrent.FileTree.TriState;

            // checked
            this.columns["checked"].updateTd = (td, row) => {
                const id = row.rowId;
                const node = that.getNode(id);

                if (td.firstElementChild === null) {
                    const treeImg = document.createElement("img");
                    treeImg.src = "images/L.svg";
                    treeImg.className = "treeLine";
                    td.append(treeImg);
                }

                let checkbox = td.children[1];
                if (checkbox === undefined) {
                    checkbox = document.createElement("input");
                    checkbox.type = "checkbox";
                    checkbox.className = "RenamingCB";
                    checkbox.addEventListener("click", (e) => {
                        e.stopPropagation();
                        const targetId = e.target.dataset.id;
                        const ids = [];
                        // when holding shift, set all files between the previously selected one and the clicked one
                        if (e.shiftKey && (that.prevCheckboxNum !== null) && (targetId !== that.prevCheckboxNum)) {
                            const targetState = that.tableBody.querySelector(`.RenamingCB[data-id="${that.prevCheckboxNum}"]`).checked;
                            const checkboxes = that.tableBody.getElementsByClassName("RenamingCB");
                            let started = false;
                            for (const cb of checkboxes) {
                                const currId = cb.dataset.id;
                                if ((currId === targetId) || (currId === that.prevCheckboxNum)) {
                                    if (started) {
                                        ids.push(currId);
                                        cb.checked = targetState;
                                        break;
                                    }
                                    started = true;
                                }
                                if (started) {
                                    ids.push(currId);
                                    cb.checked = targetState;
                                }
                            }
                        }
                        else {
                            ids.push(targetId);
                        }
                        for (const id of ids) {
                            const node = that.getNode(id);
                            node.checked = e.target.checked ? TriState.Checked : TriState.Unchecked;
                        }
                        that.updateHeaderCheckbox();
                        that.onRowSelectionChange(that.getNode(targetId));
                        that.prevCheckboxNum = targetId;
                    });
                    checkbox.indeterminate = false;
                    td.append(checkbox);
                }
                checkbox.id = `cbRename${id}`;
                checkbox.dataset.id = id;
                checkbox.checked = (node.checked === TriState.Checked);
                checkbox.state = checkbox.checked ? TriState.Checked : TriState.Unchecked;
            };
            this.columns["checked"].staticWidth = 50;

            // original
            this.columns["original"].updateTd = function(td, row) {
                const id = row.rowId;
                const node = that.getNode(id);
                const value = this.getRowValue(row);

                let dirImg = td.children[0];
                if (dirImg === undefined) {
                    dirImg = document.createElement("img");
                    dirImg.src = "images/directory.svg";
                    dirImg.style.height = "18px";
                    dirImg.style.width = "18px";
                    dirImg.style.marginRight = "5px";
                    dirImg.style.verticalAlign = "top";
                    td.append(dirImg);
                }
                if (node.isFolder) {
                    dirImg.style.display = "inline";
                    dirImg.style.marginLeft = `${node.depth * 20}px`;
                }
                else {
                    dirImg.style.display = "none";
                }

                let span = td.children[1];
                if (span === undefined) {
                    span = document.createElement("span");
                    td.append(span);
                }
                span.textContent = value;
                span.style.marginLeft = node.isFolder ? "0" : `${(node.depth + 1) * 20}px`;
            };

            // renamed
            this.columns["renamed"].updateTd = (td, row) => {
                const id = row.rowId;
                const fileNameRenamedId = `filesTablefileRenamed${id}`;
                const node = that.getNode(id);

                let span = td.firstElementChild;
                if (span === null) {
                    span = document.createElement("span");
                    td.append(span);
                }
                span.id = fileNameRenamedId;
                span.textContent = node.renamed;
            };

            for (const column of this.columns) {
                column["getRowValue"] = function(row, pos = 0) {
                    const node = that.getNode(row.rowId);
                    return node[this.dataProperties[pos]];
                };
            }
        }

        onRowSelectionChange(row) {}

        selectRow() {}

        reselectRows(rowIds) {
            const TriState = window.qBittorrent.FileTree.TriState;
            this.deselectAll();
            for (const tr of this.getTrs()) {
                if (rowIds.includes(tr.rowId)) {
                    const node = this.getNode(tr.rowId);
                    node.checked = TriState.Checked;

                    const checkbox = tr.querySelector(".RenamingCB");
                    checkbox.state = TriState.Checked;
                    checkbox.indeterminate = false;
                    checkbox.checked = true;
                }
            }
            this.updateHeaderCheckbox();
        }

        generateRowsSignature() {
            const rowsData = [];
            for (const { full_data } of this.getRowValues())
                rowsData.push(full_data);
            return JSON.stringify(rowsData);
        }

        setupCommonEvents() {
            this.dynamicTableDiv.addEventListener("scroll", (e) => {
                // rerender on vertical scroll
                const scrollTop = this.dynamicTableDiv.scrollTop;
                if (scrollTop !== this.renderedOffset) {
                    this.renderedOffset = scrollTop;
                    this.rerender(this.renderedRows, true);
                }
            });
        }
    }

    class AddTorrentFilesTable extends TorrentFilesTable {
        // on phones the files are cards, and the page scrolls them
        get rowHeight() {
            return screenQueries.phone.matches ? 92 : super.rowHeight;
        }

        get viewOffset() {
            return screenQueries.phone.matches ? Math.max(0, -this.table.getBoundingClientRect().top) : super.viewOffset;
        }

        get viewHeight() {
            return Math.min(super.viewHeight, window.innerHeight);
        }

        setupCommonEvents() {
            super.setupCommonEvents();
            document.addEventListener("scroll", (event) => { this.renderScrolledRows(); });
        }

        initColumns() {
            this.newColumn("checked", "", "", 50, true);
            this.newColumn("name", "", "QBT_TR_JS(Name)QBT_TR[CONTEXT=TrackerListWidget]", 190, true);
            this.newColumn("size", "", "QBT_TR_JS(Total Size)QBT_TR[CONTEXT=TrackerListWidget]", 75, true);
            this.newColumn("priority", "", "QBT_TR_JS(Download Priority)QBT_TR[CONTEXT=TrackerListWidget]", 140, true);

            this.initColumnsFunctions();
        }
    }

    class RssFeedTable extends DynamicTable {
        initColumns() {
            this.newColumn("name", "", "QBT_TR_JS(RSS feeds)QBT_TR[CONTEXT=FeedListWidget]", -1, true);

            // map name row to "[name] ([unread])"
            this.columns["name"].dataProperties.push("unread", "status");
            this.columns["name"].updateTd = (td, row) => {
                td.style.display = "block";

                const data = row.full_data;
                const name = data.name;
                const indentation = data.indentation;
                const value = `${name} (${data.unread})`;

                let statusImg = "images/application-rss.svg";
                switch (data.status) {
                    case "hasError":
                        statusImg = "images/task-reject.svg";
                        break;
                    case "isLoading":
                        statusImg = "images/spinner.svg";
                        break;
                    case "unread":
                        statusImg = "images/mail-inbox.svg";
                        break;
                    case "isFolder":
                        statusImg = "images/folder-documents.svg";
                        break;
                }
                let img = td.children[0];
                if (img === undefined) {
                    img = document.createElement("img");
                    img.className = "stateIcon";
                    img.style.width = "20px";
                    img.style.paddingRight = "5px";
                    img.style.marginBottom = "-3px";
                    td.append(img);
                }
                img.title = value;
                img.src = statusImg;
                img.style.marginLeft = `${indentation * 20}px`;

                let span = td.children[1];
                if (span === undefined) {
                    span = document.createElement("span");
                    td.append(span);
                }
                span.textContent = value;
            };
        }
        setupHeaderMenu() {}
        setupHeaderEvents() {}
        getFilteredAndSortedRows() {
            return [...this.getRowValues()];
        }
        selectRow(rowId) {
            super.selectRow(rowId);

            const row = this.getRow(rowId);
            const path = row.full_data.dataPath;
            window.qBittorrent.Rss.showRssFeed(path);
        }
        setupCommonEvents() {
            super.setupCommonEvents();
            this.dynamicTableDiv.addEventListener("dblclick", (e) => {
                const tr = e.target.closest("tr");
                if (!tr || (tr.rowId === "0"))
                    return;

                window.qBittorrent.Rss.moveItem(this.getRow(tr.rowId).full_data.dataPath);
            });
        }
        updateRowElement(tr, rowId, top) {
            super.updateRowElement(tr, rowId, top);
            tr.style.width = "100%";
        }
    }

    class RssArticleTable extends DynamicTable {
        initColumns() {
            this.newColumn("name", "", "QBT_TR_JS(Torrents: (double-click to download))QBT_TR[CONTEXT=RSSWidget]", -1, true);

            this.columns["name"].updateTd = (td, row) => {
                td.style.display = "block";

                const data = row.full_data;
                setCellText(td, data.name);
                td.title = data.name;

                const tr = td.parentElement;
                tr.classList.toggle("unreadArticle", !data.isRead);
            };
        }
        setupHeaderMenu() {}
        setupHeaderEvents() {}
        getFilteredAndSortedRows() {
            return [...this.getRowValues()];
        }
        selectRow(rowId) {
            super.selectRow(rowId);

            const tr = this.getTrByRowId(rowId);
            tr.classList.remove("unreadArticle");

            const row = this.getRow(rowId);
            const data = row.full_data;
            data.isRead = true;
            window.qBittorrent.Rss.showDetails(data.feedUid, data.dataId);
        }

        setupCommonEvents() {
            super.setupCommonEvents();
            this.dynamicTableDiv.addEventListener("dblclick", (e) => {
                const tr = e.target.closest("tr");
                if (!tr)
                    return;

                const { name, torrentURL } = this.getRow(tr.rowId).full_data;
                qBittorrent.Client.createAddTorrentWindow(name, torrentURL);
            });
        }
        updateRowElement(tr, rowId, top) {
            super.updateRowElement(tr, rowId, top);
            tr.style.width = "100%";
        }
    }

    class RssDownloaderRulesTable extends DynamicTable {
        initColumns() {
            this.newColumn("checked", "", "", 30, true);
            this.newColumn("name", "", "", -1, true);

            this.columns["checked"].updateTd = (td, row) => {
                let checkbox = td.firstElementChild;
                if (checkbox === null) {
                    checkbox = document.createElement("input");
                    checkbox.type = "checkbox";
                    checkbox.addEventListener("click", (e) => {
                        const rowId = td.parentElement.rowId;
                        this.updateRowData({
                            rowId: rowId,
                            checked: checkbox.checked
                        });
                        window.qBittorrent.RssDownloader.modifyRuleState(this.getRow(rowId).full_data.name, "enabled", checkbox.checked);
                        e.stopPropagation();
                    });

                    td.append(checkbox);
                }
                checkbox.checked = row.full_data.checked;
            };
            this.columns["checked"].staticWidth = 50;
        }
        setupHeaderMenu() {}
        setupHeaderEvents() {}
        getFilteredAndSortedRows() {
            return [...this.getRowValues()];
        }

        setupCommonEvents() {
            super.setupCommonEvents();
            this.dynamicTableDiv.addEventListener("dblclick", (e) => {
                const tr = e.target.closest("tr");
                if (!tr)
                    return;

                window.qBittorrent.RssDownloader.renameRule(this.getRow(tr.rowId).full_data.name);
            });
        }
        selectRow(rowId) {
            super.selectRow(rowId);

            const row = this.getRow(rowId);
            const name = row.full_data.name;
            window.qBittorrent.RssDownloader.showRule(name);
        }
        updateRowElement(tr, rowId, top) {
            super.updateRowElement(tr, rowId, top);
            tr.style.width = "100%";
        }
    }

    class RssDownloaderFeedSelectionTable extends DynamicTable {
        initColumns() {
            this.newColumn("checked", "", "", 30, true);
            this.newColumn("name", "", "", -1, true);

            this.columns["checked"].updateTd = (td, row) => {
                let checkbox = td.firstElementChild;
                if (checkbox === null) {
                    checkbox = document.createElement("input");
                    checkbox.type = "checkbox";
                    checkbox.addEventListener("click", (e) => {
                        this.updateRowData({
                            rowId: td.parentElement.rowId,
                            checked: checkbox.checked
                        });
                        e.stopPropagation();
                    });

                    td.append(checkbox);
                }
                checkbox.checked = row.full_data.checked;
            };
            this.columns["checked"].staticWidth = 50;
        }
        setupHeaderMenu() {}
        setupHeaderEvents() {}
        getFilteredAndSortedRows() {
            return [...this.getRowValues()];
        }
        selectRow() {}
        updateRowElement(tr, rowId, top) {
            super.updateRowElement(tr, rowId, top);
            tr.style.width = "100%";
        }
    }

    class RssDownloaderArticlesTable extends DynamicTable {
        initColumns() {
            this.newColumn("name", "", "", -1, true);

            this.columns["name"].updateTd = (td, row) => {
                td.style.display = "block";

                const data = row.full_data;
                setCellText(td, data.name);
                td.title = data.name;
                const tr = td.parentElement;
                tr.classList.toggle("articleTableFeed", data.isFeed);
                tr.classList.toggle("articleTableArticle", !data.isFeed);
            };
        }
        setupHeaderMenu() {}
        setupHeaderEvents() {}
        getFilteredAndSortedRows() {
            return [...this.getRowValues()];
        }
        selectRow() {}
        updateRowElement(tr, rowId, top) {
            super.updateRowElement(tr, rowId, top);
            tr.style.width = "100%";
        }
    }

    class LogMessageTable extends DynamicTable {
        filterText = "";

        initColumns() {
            this.newColumn("rowId", "", "QBT_TR_JS(ID)QBT_TR[CONTEXT=ExecutionLogWidget]", 50, true);
            this.newColumn("message", "", "QBT_TR_JS(Message)QBT_TR[CONTEXT=ExecutionLogWidget]", 350, true);
            this.newColumn("timestamp", "", "QBT_TR_JS(Timestamp)QBT_TR[CONTEXT=ExecutionLogWidget]", 150, true);
            this.newColumn("type", "", "QBT_TR_JS(Log Type)QBT_TR[CONTEXT=ExecutionLogWidget]", 100, true);
            this.initColumnsFunctions();
        }

        initColumnsFunctions() {
            this.columns["timestamp"].updateTd = function(td, row) {
                const date = toDateString(this.getRowValue(row));
                setCellText(td, date);
                td.title = date;
            };

            this.columns["type"].updateTd = function(td, row) {
                // Type of the message: Log::NORMAL: 1, Log::INFO: 2, Log::WARNING: 4, Log::CRITICAL: 8
                let logLevel, addClass;
                switch (Number(this.getRowValue(row))) {
                    case 1:
                        logLevel = "QBT_TR_JS(Normal)QBT_TR[CONTEXT=ExecutionLogWidget]";
                        addClass = "logNormal";
                        break;
                    case 2:
                        logLevel = "QBT_TR_JS(Info)QBT_TR[CONTEXT=ExecutionLogWidget]";
                        addClass = "logInfo";
                        break;
                    case 4:
                        logLevel = "QBT_TR_JS(Warning)QBT_TR[CONTEXT=ExecutionLogWidget]";
                        addClass = "logWarning";
                        break;
                    case 8:
                        logLevel = "QBT_TR_JS(Critical)QBT_TR[CONTEXT=ExecutionLogWidget]";
                        addClass = "logCritical";
                        break;
                    default:
                        logLevel = "QBT_TR_JS(Unknown)QBT_TR[CONTEXT=ExecutionLogWidget]";
                        addClass = "logUnknown";
                        break;
                }
                setCellText(td, logLevel);
                td.title = logLevel;
                td.closest("tr").classList.add(`logTableRow${addClass}`);
            };
        }

        getFilteredAndSortedRows() {
            let filteredRows = [];
            this.filterText = window.qBittorrent.Log.getFilterText();
            const filterTerms = (this.filterText.length > 0) ? this.filterText.toLowerCase().split(" ") : [];
            const logLevels = window.qBittorrent.Log.getSelectedLevels();
            if ((filterTerms.length > 0) || (logLevels.length < 4)) {
                for (const row of this.getRowValues()) {
                    if (!logLevels.includes(row.full_data.type.toString()))
                        continue;

                    if ((filterTerms.length > 0) && !window.qBittorrent.Misc.containsAllTerms(row.full_data.message, filterTerms))
                        continue;

                    filteredRows.push(row);
                }
            }
            else {
                filteredRows = [...this.getRowValues()];
            }

            filteredRows.sort(this.rowComparator());

            this.filteredLength = filteredRows.length;

            return filteredRows;
        }
    }

    class LogPeerTable extends LogMessageTable {
        initColumns() {
            this.newColumn("rowId", "", "QBT_TR_JS(ID)QBT_TR[CONTEXT=ExecutionLogWidget]", 50, true);
            this.newColumn("ip", "", "QBT_TR_JS(IP)QBT_TR[CONTEXT=ExecutionLogWidget]", 150, true);
            this.newColumn("timestamp", "", "QBT_TR_JS(Timestamp)QBT_TR[CONTEXT=ExecutionLogWidget]", 150, true);
            this.newColumn("blocked", "", "QBT_TR_JS(Status)QBT_TR[CONTEXT=ExecutionLogWidget]", 150, true);
            this.newColumn("reason", "", "QBT_TR_JS(Reason)QBT_TR[CONTEXT=ExecutionLogWidget]", 150, true);

            this.columns["timestamp"].updateTd = function(td, row) {
                const date = toDateString(this.getRowValue(row));
                setCellText(td, date);
                td.title = date;
            };

            this.columns["blocked"].updateTd = function(td, row) {
                let status, addClass;
                if (this.getRowValue(row)) {
                    status = "QBT_TR_JS(Blocked)QBT_TR[CONTEXT=ExecutionLogWidget]";
                    addClass = "peerBlocked";
                }
                else {
                    status = "QBT_TR_JS(Banned)QBT_TR[CONTEXT=ExecutionLogWidget]";
                    addClass = "peerBanned";
                }
                setCellText(td, status);
                td.title = status;
                td.closest("tr").classList.add(`logTableRow${addClass}`);
            };
        }

        getFilteredAndSortedRows() {
            let filteredRows = [];
            this.filterText = window.qBittorrent.Log.getFilterText();
            const filterTerms = (this.filterText.length > 0) ? this.filterText.toLowerCase().split(" ") : [];
            if (filterTerms.length > 0) {
                for (const row of this.getRowValues()) {
                    if ((filterTerms.length > 0) && !window.qBittorrent.Misc.containsAllTerms(row.full_data.ip, filterTerms))
                        continue;

                    filteredRows.push(row);
                }
            }
            else {
                filteredRows = [...this.getRowValues()];
            }

            filteredRows.sort(this.rowComparator());

            return filteredRows;
        }
    }

    class TorrentWebseedsTable extends DynamicTable {
        initColumns() {
            this.newColumn("url", "", "QBT_TR_JS(URL)QBT_TR[CONTEXT=HttpServer]", 500, true);
        }
    }

    class TorrentCreationTasksTable extends DynamicTable {
        initColumns() {
            this.newColumn("state_icon", "", "QBT_TR_JS(Status Icon)QBT_TR[CONTEXT=TorrentCreator]", 30, false);
            this.newColumn("source_path", "", "QBT_TR_JS(Source Path)QBT_TR[CONTEXT=TorrentCreator]", 200, true);
            this.newColumn("progress", "", "QBT_TR_JS(Progress)QBT_TR[CONTEXT=TorrentCreator]", 85, true);
            this.newColumn("status", "", "QBT_TR_JS(Status)QBT_TR[CONTEXT=TorrentCreator]", 100, true);
            this.newColumn("torrent_format", "", "QBT_TR_JS(Format)QBT_TR[CONTEXT=TorrentCreator]", 100, true);
            this.newColumn("piece_size", "", "QBT_TR_JS(Piece Size)QBT_TR[CONTEXT=TorrentCreator]", 100, true);
            this.newColumn("ignore_dotfiles", "", "QBT_TR_JS(Ignore Dotfiles)QBT_TR[CONTEXT=TorrentCreator]", 30, true);
            this.newColumn("private", "", "QBT_TR_JS(Private)QBT_TR[CONTEXT=TorrentCreator]", 30, true);
            this.newColumn("added_on", "", "QBT_TR_JS(Added On)QBT_TR[CONTEXT=TorrentCreator]", 100, true);
            this.newColumn("start_on", "", "QBT_TR_JS(Started On)QBT_TR[CONTEXT=TorrentCreator]", 100, true);
            this.newColumn("completion_on", "", "QBT_TR_JS(Completed On)QBT_TR[CONTEXT=TorrentCreator]", 100, true);
            this.newColumn("trackers", "", "QBT_TR_JS(Trackers)QBT_TR[CONTEXT=TorrentCreator]", 100, true);
            this.newColumn("web_seeds", "", "QBT_TR_JS(Web Seeds)QBT_TR[CONTEXT=TorrentCreator]", 100, false);
            this.newColumn("comment", "", "QBT_TR_JS(Comment)QBT_TR[CONTEXT=TorrentCreator]", 100, true);
            this.newColumn("source", "", "QBT_TR_JS(Source)QBT_TR[CONTEXT=TorrentCreator]", 100, false);
            this.newColumn("error_message", "", "QBT_TR_JS(Error Message)QBT_TR[CONTEXT=TorrentCreator]", 100, true);

            this.columns["state_icon"].dataProperties[0] = "status";
            this.columns["source_path"].dataProperties.push("status");

            this.initColumnsFunctions();
        }

        initColumnsFunctions() {
            const getStateIconClasses = (state) => {
                let stateClass = "stateUnknown";
                // normalize states
                switch (state) {
                    case "Running":
                        stateClass = "stateRunning";
                        break;
                    case "Queued":
                        stateClass = "stateQueued";
                        break;
                    case "Finished":
                        stateClass = "stateStoppedUP";
                        break;
                    case "Failed":
                        stateClass = "stateError";
                        break;
                }

                return `stateIcon ${stateClass}`;
            };

            // state_icon
            this.columns["state_icon"].updateTd = function(td, row) {
                const state = this.getRowValue(row);
                let div = td.firstElementChild;
                if (div === null) {
                    div = document.createElement("div");
                    td.append(div);
                }

                div.className = `${getStateIconClasses(state)} stateIconColumn`;
            };

            this.columns["state_icon"].onVisibilityChange = (columnName) => {
                // show state icon in source path column only when standalone
                // state icon column is hidden
                this.updateColumn("source_path", true);
            };

            // source_path
            this.columns["source_path"].updateTd = function(td, row) {
                const name = this.getRowValue(row, 0);
                const state = this.getRowValue(row, 1);
                let span = td.firstElementChild;
                if (span === null) {
                    span = document.createElement("span");
                    td.append(span);
                }

                span.className = this.isStateIconShown() ? getStateIconClasses(state) : "";
                setCellText(span, name);
                td.title = name;
            };

            this.columns["source_path"].isStateIconShown = () => !this.columns["state_icon"].isVisible();

            // status
            this.columns["status"].updateTd = function(td, row) {
                const state = this.getRowValue(row);
                if (!state)
                    return;

                let status = "QBT_TR_JS(Unknown)QBT_TR[CONTEXT=HttpServer]";
                switch (state) {
                    case "Queued":
                        status = "QBT_TR_JS(Queued)QBT_TR[CONTEXT=TorrentCreator]";
                        break;
                    case "Running":
                        status = "QBT_TR_JS(Running)QBT_TR[CONTEXT=TorrentCreator]";
                        break;
                    case "Finished":
                        status = "QBT_TR_JS(Finished)QBT_TR[CONTEXT=TorrentCreator]";
                        break;
                    case "Failed":
                        status = "QBT_TR_JS(Failed)QBT_TR[CONTEXT=TorrentCreator]";
                        break;
                }

                setCellText(td, status);
                td.title = status;
            };

            // torrent_format
            this.columns["torrent_format"].updateTd = function(td, row) {
                const torrentFormat = this.getRowValue(row);
                if (!torrentFormat)
                    return;

                let format = "QBT_TR_JS(Unknown)QBT_TR[CONTEXT=HttpServer]";
                switch (torrentFormat) {
                    case "v1":
                        format = "V1";
                        break;
                    case "v2":
                        format = "V2";
                        break;
                    case "hybrid":
                        format = "QBT_TR_JS(Hybrid)QBT_TR[CONTEXT=TorrentCreator]";
                        break;
                }

                setCellText(td, format);
                td.title = format;
            };

            // progress
            this.columns["progress"].updateTd = function(td, row) {
                const progress = this.getRowValue(row);

                const div = td.firstElementChild;
                if (div !== null) {
                    if (div.getValue() !== progress)
                        div.setValue(progress);
                }
                else {
                    td.append(new window.qBittorrent.ProgressBar.ProgressBar(progress));
                }
            };
            this.columns["progress"].staticWidth = 100;

            // piece_size
            this.columns["piece_size"].updateTd = function(td, row) {
                const pieceSize = this.getRowValue(row);
                const size = (pieceSize === 0) ? "QBT_TR_JS(N/A)QBT_TR[CONTEXT=TorrentCreator]" : window.qBittorrent.Misc.friendlyUnit(pieceSize, false);
                setCellText(td, size);
                td.title = size;
            };

            // ignore dotfiles
            this.columns["ignore_dotfiles"].updateTd = function(td, row) {
                const text = this.getRowValue(row)
                    ? "QBT_TR_JS(Yes)QBT_TR[CONTEXT=TorrentCreator]"
                    : "QBT_TR_JS(No)QBT_TR[CONTEXT=TorrentCreator]";
                setCellText(td, text);
                td.title = text;
            };

            // private
            this.columns["private"].updateTd = function(td, row) {
                const text = this.getRowValue(row)
                    ? "QBT_TR_JS(Yes)QBT_TR[CONTEXT=TorrentCreator]"
                    : "QBT_TR_JS(No)QBT_TR[CONTEXT=TorrentCreator]";
                setCellText(td, text);
                td.title = text;
            };

            const displayDate = function(td, row) {
                const date = toDateString(this.getRowValue(row));
                setCellText(td, date);
                td.title = date;
            };

            // added_on, start_on, completion_on
            this.columns["added_on"].updateTd = displayDate;
            this.columns["start_on"].updateTd = displayDate;
            this.columns["completion_on"].updateTd = displayDate;
        }

        setupCommonEvents() {
            super.setupCommonEvents();
            this.dynamicTableDiv.addEventListener("dblclick", (e) => {
                const tr = e.target.closest("tr");
                if (!tr)
                    return;

                this.deselectAll();
                this.selectRow(tr.rowId);

                window.qBittorrent.TorrentCreator.exportTorrents();
            });
        }
    }

    return exports();
})();
Object.freeze(window.qBittorrent.DynamicTable);

/*************************************************************/
