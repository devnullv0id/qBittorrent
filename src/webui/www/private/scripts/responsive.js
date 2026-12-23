/*
 * Bittorrent Client using Qt and libtorrent.
 * Copyright (C) 2026  qBittorrent project
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 *
 * In addition, as a special exception, the copyright holders give permission to
 * link this program with the OpenSSL project's "OpenSSL" library (or with
 * modified versions of it that use the same license as the "OpenSSL" library),
 * and distribute the linked executables. You must obey the GNU General Public
 * License in all respects for all of the code used other than "OpenSSL".  If you
 * modify file(s), you may extend this exception to your version of the file(s),
 * but you are not obligated to do so. If you do not wish to do so, delete this
 * exception statement from your version.
 */

"use strict";

window.qBittorrent ??= {};
window.qBittorrent.Responsive ??= (() => {
    const exports = () => {
        return {
            init: init,
            addLayer: addLayer,
            removeLayer: removeLayer,
            closeDrawer: closeDrawer
        };
    };

    const queries = window.qBittorrent.Screen.queries;

    // open drawers, windows and menus with their functions to close, the one on top last
    const layers = new Map();
    let isGoingBack = false;
    let openedDrawer = null;
    let stopsDoubleClick = false;

    // each layer has a history entry, so that Back closes it instead of leaving the page
    const updateHistory = () => {
        if (isGoingBack)
            return;

        const layerCount = queries.relayout.matches ? layers.size : 0;
        const entryCount = history.state?.layerCount ?? 0;
        if (entryCount > layerCount) {
            isGoingBack = true;
            history.go(layerCount - entryCount);
        }
        for (let count = entryCount + 1; count <= layerCount; ++count)
            history.pushState({ layerCount: count }, "");
    };

    // a layer brings those in it to the top with it
    const addLayer = (element, close) => {
        layers.set(element, close);
        for (const [other, closeOther] of [...layers]) {
            if (element.contains(other)) {
                layers.delete(other);
                layers.set(other, closeOther);
            }
        }
        queueMicrotask(updateHistory);
    };

    const removeLayer = (element) => {
        for (const other of [...layers.keys()]) {
            if (element.contains(other))
                layers.delete(other);
        }
        queueMicrotask(updateHistory);
    };

    const initHistory = () => {
        window.addEventListener("popstate", (event) => {
            if (queries.relayout.matches && !isGoingBack) {
                const leftLayers = [...layers.values()].slice(event.state?.layerCount ?? 0);
                for (const close of leftLayers.reverse())
                    close();
            }
            isGoingBack = false;
            updateHistory();
        });
        queries.relayout.addEventListener("change", (event) => { updateHistory(); });
        // a reload keeps the entries, but nothing is open any more
        updateHistory();
    };

    const setRestInert = (drawer, isInert) => {
        for (let element = drawer; element.id !== "desktop"; element = element.parentElement) {
            for (const sibling of element.parentElement.children) {
                if (sibling !== element)
                    sibling.inert = isInert;
            }
        }
    };

    const openDrawer = (button) => {
        const drawer = document.getElementById(button.getAttribute("aria-controls"));
        const [title, closeButton] = drawer.querySelector(".drawerHead").children;
        const scrim = document.createElement("div");
        scrim.className = "drawerScrim";
        scrim.addEventListener("click", (event) => { closeDrawer(); });
        document.body.append(scrim);

        button.setAttribute("aria-expanded", "true");
        drawer.classList.add("isOpenDrawer");
        drawer.setAttribute("aria-label", title.textContent);
        drawer.setAttribute("role", "dialog");
        setRestInert(drawer, true);
        closeButton.focus();
        openedDrawer = { button: button, drawer: drawer, scrim: scrim };
        addLayer(drawer, closeDrawer);
    };

    const closeDrawer = () => {
        if (openedDrawer === null)
            return;

        const { button, drawer, scrim } = openedDrawer;
        openedDrawer = null;
        scrim.remove();
        button.setAttribute("aria-expanded", "false");
        drawer.classList.remove("isOpenDrawer");
        drawer.removeAttribute("aria-label");
        drawer.removeAttribute("role");
        setRestInert(drawer, false);
        button.focus();
        stopsDoubleClick = true;
        removeLayer(drawer);
    };

    const initDrawers = () => {
        for (const closeButton of document.querySelectorAll(".drawerHead > button"))
            closeButton.addEventListener("click", (event) => { closeDrawer(); });

        document.addEventListener("keydown", (event) => {
            if ((event.key !== "Escape") || (openedDrawer === null))
                return;

            event.stopPropagation();
            closeDrawer();
        });

        // the second click of a double click that closed a drawer would reach what the drawer covered
        for (const type of ["click", "dblclick"]) {
            document.addEventListener(type, (event) => {
                if (event.detail < 2) {
                    stopsDoubleClick = false;
                }
                else if (stopsDoubleClick) {
                    event.preventDefault();
                    event.stopPropagation();
                }
            }, true);
        }
    };

    const initFiltersDrawer = () => {
        const button = document.getElementById("filtersButton");
        const drawer = document.getElementById("filtersColumn");
        const toolbar = document.getElementById("desktopToolbar");

        button.addEventListener("click", (event) => { openDrawer(button); });
        drawer.addEventListener("click", (event) => {
            if (event.target.closest(".filterList li") !== null)
                closeDrawer();
        });
        queries.drawer.addEventListener("change", (event) => { closeDrawer(); });

        new MutationObserver(() => {
            button.hidden = drawer.classList.contains("invisible");
        }).observe(drawer, { attributeFilter: ["class"] });

        new MutationObserver(() => {
            if (toolbar.classList.contains("invisible"))
                document.getElementById("desktopNavbar").append(button);
            else
                document.getElementById("torrentsFilterToolbar").prepend(button);
        }).observe(toolbar, { attributeFilter: ["class"] });
    };

    const initMenuDrawer = () => {
        const button = document.getElementById("menuButton");
        const drawer = document.getElementById("desktopNavbar");

        button.addEventListener("click", (event) => { openDrawer(button); });
        // before the chosen entry opens a window, which takes the focus
        drawer.addEventListener("click", (event) => {
            const name = event.target.closest("#desktopNavbar > ul > li > a");
            if (name !== null)
                name.ariaExpanded = String(name.ariaExpanded !== "true");
            else if (event.target.closest("li") !== null)
                closeDrawer();
        }, true);
        queries.phone.addEventListener("change", (event) => {
            if (openedDrawer?.drawer === drawer)
                closeDrawer();
        });
    };

    // on small screens the header makes room for the transfer list while that is scrolled down
    const initSlidingHeader = () => {
        const SLIDE_DISTANCE = 50;
        const SLIDING_PARTS = "#desktopHeader, #filtersColumn, #filtersColumnHandle, #mainColumn.isReversed, #mainColumn:not(.isReversed) > #transferList > div";
        const header = document.getElementById("desktopHeader");
        let animations = [];
        let isHidden = false;
        let turningPoint = 0;

        const setHidden = (value) => {
            for (const animation of animations)
                animation.cancel();
            isHidden = value;
            header.style.marginTop = isHidden ? `-${header.offsetHeight}px` : "";
        };

        const slide = () => {
            const height = header.offsetHeight;
            setHidden(!isHidden);
            if (window.matchMedia("(prefers-reduced-motion: reduce)").matches)
                return;

            header.style.marginTop = `-${height}px`;
            const places = isHidden ? [`0 ${height}px`, "0"] : ["0", `0 ${height}px`];
            animations = [...document.querySelectorAll(SLIDING_PARTS)].map((part) => part.animate({ translate: places }, { duration: 200, easing: "ease", fill: "both" }));
            animations[0].addEventListener("finish", (event) => { setHidden(isHidden); });
        };

        document.getElementById("transferList").addEventListener("scroll", (event) => {
            const list = event.target;
            if (!queries.small.matches || (list.id !== "torrentsTableDiv"))
                return;

            const end = list.scrollHeight - list.clientHeight;
            const top = Math.min(list.scrollTop, end); // iOS scrolls past the end and back
            turningPoint = isHidden ? Math.max(turningPoint, top) : Math.min(turningPoint, top);
            const isFar = Math.abs(top - turningPoint) > SLIDE_DISTANCE;
            const isDue = isHidden
                ? (isFar || (top < SLIDE_DISTANCE))
                : (isFar && ((end - top) > header.offsetHeight) && (header.querySelector(":is(input, select):focus") === null));
            if (isDue) {
                turningPoint = top;
                slide();
            }
        }, { capture: true, passive: true });

        header.addEventListener("focusin", (event) => { setHidden(false); });
        queries.small.addEventListener("change", (event) => { setHidden(false); });
        new ResizeObserver(() => { setHidden(isHidden); }).observe(header);
    };

    const init = () => {
        initHistory();
        initDrawers();
        initFiltersDrawer();
        initMenuDrawer();
        initSlidingHeader();
    };

    return exports();
})();
Object.freeze(window.qBittorrent.Responsive);
