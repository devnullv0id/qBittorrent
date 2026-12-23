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
            closeDrawer: closeDrawer
        };
    };

    const queries = window.qBittorrent.Screen.queries;

    let openedDrawer = null;
    let stopsDoubleClick = false;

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

    const init = () => {
        initDrawers();
        initFiltersDrawer();
    };

    return exports();
})();
Object.freeze(window.qBittorrent.Responsive);
