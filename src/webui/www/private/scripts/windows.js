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
window.qBittorrent.Windows ??= (() => {
    const exports = () => {
        return {
            instances: instances,
            open: open,
            close: close
        };
    };

    // sizes of the whole window
    const RESIZE_LIMIT = Object.freeze({ x: [250, 2500], y: [125, 2000] });

    // open windows by id, the one on top last
    const instances = new Map();

    const clamp = (value, min, max) => Math.min(Math.max(value, min), max);

    // width and height are those of the content
    const place = (windowEl, box) => {
        for (const [name, value] of Object.entries(box))
            windowEl.style.setProperty(`--window-${name}`, `${value}px`);
    };

    const center = (windowEl) => {
        const { clientWidth, clientHeight } = document.documentElement;
        place(windowEl, {
            left: Math.max(0, Math.round((clientWidth - windowEl.offsetWidth) / 2)),
            top: Math.max(0, Math.round((clientHeight - windowEl.offsetHeight) / 2))
        });
    };

    const initTitleBar = (instance) => {
        const { options, windowEl } = instance;
        const titleBarEl = windowEl.querySelector(".windowTitleBar");

        const titleEl = document.createElement("h3");
        titleEl.className = "windowTitle";
        titleEl.style.backgroundImage = `url("${options.icon}")`;
        titleEl.textContent = options.title;
        titleBarEl.append(titleEl);

        window.qBittorrent.Misc.addDragEvents(titleBarEl, () => {
            const { offsetLeft, offsetTop } = windowEl;
            const maxLeft = document.documentElement.clientWidth - windowEl.offsetWidth;
            const maxTop = document.documentElement.clientHeight - windowEl.offsetHeight;
            return (x, y) => {
                place(windowEl, {
                    left: clamp((offsetLeft + x), Math.min(0, maxLeft), Math.max(0, maxLeft)),
                    top: clamp((offsetTop + y), Math.min(0, maxTop), Math.max(0, maxTop))
                });
            };
        });

        windowEl.querySelector(".windowCloseButton").addEventListener("click", (event) => { close(windowEl); });
    };

    const initHandle = (instance, handleEl) => {
        const { windowEl, contentWrapperEl } = instance;
        const { edge } = handleEl.dataset;
        const { x: [minWidth, maxWidth], y: [minHeight, maxHeight] } = RESIZE_LIMIT;

        window.qBittorrent.Misc.addDragEvents(handleEl, () => {
            const { offsetLeft, offsetTop, offsetWidth, offsetHeight } = windowEl;
            const right = offsetLeft + offsetWidth;
            const bottom = offsetTop + offsetHeight;
            const frameHeight = offsetHeight - contentWrapperEl.offsetHeight;
            return (x, y) => {
                if (edge.includes("e"))
                    place(windowEl, { width: clamp((offsetWidth + x), minWidth, maxWidth) });
                if (edge.includes("s"))
                    place(windowEl, { height: (clamp((offsetHeight + y), minHeight, maxHeight) - frameHeight) });
                if (edge.includes("w")) {
                    const width = clamp((offsetWidth - x), minWidth, Math.min(maxWidth, right));
                    place(windowEl, { left: (right - width), width: width });
                }
                if (edge.includes("n")) {
                    const height = clamp((offsetHeight - y), minHeight, Math.min(maxHeight, bottom));
                    place(windowEl, { height: (height - frameHeight), top: (bottom - height) });
                }
            };
        });
    };

    const loadContent = async (instance) => {
        const { options, windowEl, contentEl } = instance;

        windowEl.classList.add("isLoading");
        try {
            await window.qBittorrent.Misc.loadView(contentEl, options.contentURL);
        }
        catch (error) {
            contentEl.textContent = error.message;
        }
        windowEl.classList.remove("isLoading");
        // only now is its height known
        center(windowEl);
    };

    const open = (options) => {
        const openInstance = instances.get(options.id);
        if (openInstance !== undefined) {
            openInstance.windowEl.animate({ translate: ["-3px", "3px"] }, { direction: "alternate", duration: 50, iterations: 8 });
            return;
        }

        const windowEl = document.getElementById("windowTemplate").content.cloneNode(true).firstElementChild;
        const instance = {
            options: options,
            windowEl: windowEl,
            contentWrapperEl: windowEl.querySelector(".windowContentWrapper"),
            contentEl: windowEl.querySelector(".windowContent")
        };
        instances.set(options.id, instance);

        windowEl.id = options.id;
        place(windowEl, { width: options.width });
        initTitleBar(instance);
        for (const handleEl of windowEl.querySelectorAll(".windowHandle"))
            initHandle(instance, handleEl);

        document.body.append(windowEl);
        center(windowEl);
        document.getElementById("modalOverlay").classList.remove("invisible");

        loadContent(instance);
    };

    const close = (windowEl) => {
        if (instances.get(windowEl.id)?.windowEl !== windowEl)
            return;

        instances.delete(windowEl.id);
        windowEl.remove();
        document.getElementById("modalOverlay").classList.toggle("invisible", (instances.size === 0));
        MochaUI.focusWindow(MochaUI.getWindowWithHighestZindex());
    };

    document.getElementById("modalOverlay").addEventListener("click", (event) => {
        const { options, windowEl } = [...instances.values()].at(-1);
        if (options.modalOverlayClose !== false)
            close(windowEl);
    });

    return exports();
})();
Object.freeze(window.qBittorrent.Windows);
