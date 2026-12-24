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
window.qBittorrent.Screen ??= (() => {
    const exports = () => {
        return {
            queries: queries,
            setClasses: setClasses,
            setDensity: setDensity
        };
    };

    const queries = Object.freeze({
        phone: window.matchMedia("(width < 760px)"),
        drawer: window.matchMedia("(width < 1100px)"),
        relayout: window.matchMedia("(pointer: coarse), (width < 1100px)"),
        small: window.matchMedia("(width < 760px), (height < 620px), (pointer: coarse) and (height < 900px)"),
        coarse: window.matchMedia("(pointer: coarse)")
    });

    // the page is drawn before the server has sent its density
    let density = localStorage.getItem("display_density");

    const setClasses = () => {
        const frames = [...document.querySelectorAll(".windowFrame")];
        for (const page of [document, ...frames.map((iframeEl) => iframeEl.contentDocument)]) {
            // the browser's own error page
            if (page === null)
                continue;

            const { classList } = page.documentElement;
            classList.toggle("compact", (density === "compact"));
            classList.toggle("responsivePhone", queries.phone.matches);
            classList.toggle("responsiveDrawer", queries.drawer.matches);
            classList.toggle("responsiveSmall", queries.small.matches);
        }
    };

    const setDensity = (newDensity) => {
        density = newDensity;
        new window.qBittorrent.LocalPreferences.LocalPreferences().set("display_density", (density ?? "default"));
        setClasses();
    };

    for (const query of Object.values(queries))
        query.addEventListener("change", (event) => { setClasses(); });
    setClasses();

    return exports();
})();
Object.freeze(window.qBittorrent.Screen);
