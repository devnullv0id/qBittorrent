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
    const DEFAULT_RESIZE_LIMIT = Object.freeze({ x: [250, 2500], y: [125, 2000] });

    // open windows by id, the one on top last
    const instances = new Map();
    let highestZIndex = 100;

    const clamp = (value, min, max) => Math.min(Math.max(value, min), max);

    const isModal = (instance) => instance.options.type === "modalDialog";
    const isNotification = (instance) => instance.options.type === "notification";
    // by a modal window
    const isCovered = (instance) => instance.windowEl.closest("[inert]") !== null;

    // width and height are those of the content
    const place = (windowEl, box) => {
        for (const [name, value] of Object.entries(box))
            windowEl.style.setProperty(`--window-${name}`, `${value}px`);
    };

    // a window stays centered until it is moved
    const move = (windowEl, left, top) => {
        const { clientWidth, clientHeight } = document.documentElement;
        place(windowEl, {
            left: clamp(left, 0, (clientWidth - windowEl.offsetWidth)),
            top: clamp(top, 0, (clientHeight - windowEl.offsetHeight))
        });
        windowEl.classList.add("isMoved");
    };

    const keepOnScreen = new ResizeObserver((entries) => {
        for (const windowEl of document.querySelectorAll(".window.isMoved:not(.isMaximized)"))
            move(windowEl, windowEl.offsetLeft, windowEl.offsetTop);
    });
    keepOnScreen.observe(document.documentElement);

    // on phones, a window as high as the screen covers it
    const setFullScreen = (windowEl) => {
        windowEl.classList.remove("isFullScreen");
        windowEl.classList.toggle("isFullScreen", (windowEl.offsetHeight === document.documentElement.clientHeight));
    };

    new ResizeObserver((entries) => {
        for (const { windowEl } of instances.values())
            setFullScreen(windowEl);
    }).observe(document.documentElement);

    const blur = () => {
        for (const { windowEl } of instances.values())
            windowEl.classList.remove("isFocused");
    };

    const focus = (instance) => {
        const { options, windowEl } = instance;
        if (isNotification(instance) || isCovered(instance) || windowEl.classList.contains("isFocused"))
            return;

        blur();
        windowEl.classList.add("isFocused");
        if (!isModal(instance))
            windowEl.style.zIndex = ++highestZIndex;
        instances.delete(options.id);
        instances.set(options.id, instance);
        window.qBittorrent.Responsive.addLayer(windowEl, () => { close(windowEl); });
    };

    // the page in a frame can move the focus on to its own field
    const takeFocus = (instance) => {
        const { windowEl } = instance;
        if (isCovered(instance) || windowEl.contains(document.activeElement))
            return;

        // Firefox leaves the focus in a frame otherwise
        document.activeElement.blur();
        (windowEl.querySelector(".windowFrame") ?? windowEl).focus({ preventScroll: true });
    };

    // instead of opening a window twice
    const showAgain = (instance) => {
        const { windowEl } = instance;
        windowEl.classList.remove("isCollapsed");
        focus(instance);
        takeFocus(instance);
        windowEl.animate({ translate: ["-3px", "3px"] }, { direction: "alternate", duration: 50, iterations: 8 });
    };

    const initTitleBar = (instance) => {
        const { options, windowEl } = instance;
        const titleBarEl = windowEl.querySelector(".windowTitleBar");
        const maximizeButtonEl = windowEl.querySelector(".windowMaximizeButton");

        const titleEl = document.createElement("h3");
        titleEl.className = "windowTitle";
        titleEl.id = `${options.id}_title`;
        if (options.icon !== undefined) {
            titleEl.style.backgroundImage = `url("${options.icon}")`;
            titleEl.style.paddingLeft = "28px";
        }
        titleEl.textContent = options.title;
        titleBarEl.append(titleEl);
        windowEl.setAttribute("aria-labelledby", titleEl.id);

        window.qBittorrent.Misc.addDragEvents(titleBarEl, () => {
            const { offsetLeft, offsetTop } = windowEl;
            return (x, y) => { move(windowEl, (offsetLeft + x), (offsetTop + y)); };
        });

        windowEl.querySelector(".windowCloseButton").addEventListener("click", (event) => { close(windowEl); });
        // some dialogs take every Enter in their window
        windowEl.querySelector(".windowControls").addEventListener("keydown", (event) => {
            if (event.key === "Enter")
                event.stopPropagation();
        });

        if (options.maximizable === true) {
            maximizeButtonEl.addEventListener("click", (event) => {
                windowEl.classList.remove("isCollapsed");
                const isMaximized = windowEl.classList.toggle("isMaximized");
                maximizeButtonEl.title = isMaximized ? "QBT_TR_JS(Restore)QBT_TR[CONTEXT=MainWindow]" : "QBT_TR_JS(Maximize)QBT_TR[CONTEXT=MainWindow]";
                maximizeButtonEl.setAttribute("aria-label", maximizeButtonEl.title);
            });
        }
        else {
            maximizeButtonEl.remove();
        }

        if (!isModal(instance)) {
            titleBarEl.addEventListener("dblclick", (event) => {
                move(windowEl, windowEl.offsetLeft, windowEl.offsetTop);
                windowEl.classList.toggle("isCollapsed");
            });
        }
    };

    const initHandle = (instance, handleEl) => {
        const { options, windowEl, contentWrapperEl } = instance;
        const { edge } = handleEl.dataset;
        const { x: [minWidth, maxWidth = Infinity], y: [minHeight, maxHeight = Infinity] } = options.resizeLimit ?? DEFAULT_RESIZE_LIMIT;

        window.qBittorrent.Misc.addDragEvents(handleEl, () => {
            const { clientWidth, clientHeight } = document.documentElement;
            const { offsetLeft, offsetTop, offsetWidth, offsetHeight } = windowEl;
            const right = offsetLeft + offsetWidth;
            const bottom = offsetTop + offsetHeight;
            const frameHeight = offsetHeight - contentWrapperEl.offsetHeight;
            move(windowEl, offsetLeft, offsetTop);
            return (x, y) => {
                if (edge.includes("e"))
                    place(windowEl, { width: clamp((offsetWidth + x), minWidth, Math.min(maxWidth, (clientWidth - offsetLeft))) });
                if (edge.includes("s"))
                    place(windowEl, { height: (clamp((offsetHeight + y), minHeight, Math.min(maxHeight, (clientHeight - offsetTop))) - frameHeight) });
                if (edge.includes("w")) {
                    place(windowEl, { width: clamp((offsetWidth - x), minWidth, Math.min(maxWidth, right)) });
                    place(windowEl, { left: (right - windowEl.offsetWidth) });
                }
                if (edge.includes("n")) {
                    place(windowEl, { height: (clamp((offsetHeight - y), minHeight, Math.min(maxHeight, bottom)) - frameHeight) });
                    place(windowEl, { top: (bottom - windowEl.offsetHeight) });
                }
            };
        }, () => { options.onResize?.(); });
    };

    const loadContent = async (instance) => {
        const { options, windowEl, contentEl } = instance;

        if (options.content !== undefined) {
            contentEl.append(options.content);
            return;
        }

        const finishLoading = () => {
            setFullScreen(windowEl);
            windowEl.classList.remove("isLoading");
            options.onContentLoaded?.();
        };

        windowEl.classList.add("isLoading");
        if (options.loadMethod === "iframe") {
            const iframeEl = document.createElement("iframe");
            iframeEl.id = `${options.id}_iframe`;
            iframeEl.className = "windowFrame";
            iframeEl.src = options.contentURL;
            iframeEl.addEventListener("load", (event) => {
                const { contentDocument, contentWindow } = iframeEl;
                // null for the browser's own error page
                if (contentDocument !== null) {
                    const setPageHeight = () => {
                        const { height } = contentDocument.documentElement.getBoundingClientRect();
                        place(windowEl, { "page-height": Math.ceil(height) });
                    };
                    new contentWindow.ResizeObserver(setPageHeight).observe(contentDocument.documentElement);
                    setPageHeight();
                }
                finishLoading();
            });
            contentEl.replaceWith(iframeEl);
            return;
        }

        try {
            await window.qBittorrent.Misc.loadView(contentEl, options.contentURL);
        }
        catch (error) {
            windowEl.classList.remove("isLoading");
            contentEl.textContent = error.message;
            return;
        }
        if (windowEl.isConnected)
            finishLoading();
    };

    // only the modal window on top can be used
    const updateOverlay = () => {
        const topModal = [...instances.values()].findLast(isModal);
        document.getElementById("modalOverlay").classList.toggle("invisible", (topModal === undefined));
        document.getElementById("desktop").inert = (topModal !== undefined);
        for (const instance of instances.values())
            instance.windowEl.inert = isModal(instance) && (instance !== topModal);
    };

    const open = (options) => {
        window.qBittorrent.Responsive.closeDrawer();

        const openInstance = instances.get(options.id);
        if (openInstance !== undefined) {
            showAgain(openInstance);
            return;
        }

        const windowEl = document.getElementById("windowTemplate").content.cloneNode(true).firstElementChild;
        const instance = {
            options: options,
            windowEl: windowEl,
            contentWrapperEl: windowEl.querySelector(".windowContentWrapper"),
            contentEl: windowEl.querySelector(".windowContent"),
            // a frame forgets which of its fields had the focus
            returnFocusTo: [document.activeElement, document.activeElement.contentDocument?.activeElement]
        };
        instances.set(options.id, instance);

        windowEl.id = options.id;
        windowEl.setAttribute("role", (isNotification(instance) ? "alert" : "dialog"));
        if (options.type !== undefined)
            windowEl.classList.add(options.type);
        place(windowEl, { width: options.width });
        if (options.height === undefined)
            windowEl.classList.add("isPageSized");
        else
            place(windowEl, { height: options.height });
        if (options.scrollbars === false)
            instance.contentWrapperEl.style.overflow = "hidden";
        instance.contentEl.id = `${options.id}_content`;
        initTitleBar(instance);
        for (const handleEl of windowEl.querySelectorAll(".windowHandle")) {
            if (options.resizable === false)
                handleEl.remove();
            else
                initHandle(instance, handleEl);
        }

        const toolbarEl = windowEl.querySelector(".windowToolbar");
        if (options.toolbarURL === undefined)
            toolbarEl.remove();
        else
            window.qBittorrent.Misc.loadView(toolbarEl, options.toolbarURL).catch(console.error);

        const container = (options.type === undefined) ? document.getElementById("desktop") : document.body;
        container.append(windowEl);
        keepOnScreen.observe(windowEl);
        focus(instance);
        updateOverlay();
        if (options.closeAfter !== undefined)
            setTimeout(close, options.closeAfter, windowEl);

        loadContent(instance);
        if (!isNotification(instance))
            takeFocus(instance);
    };

    const close = (windowEl) => {
        const instance = instances.get(windowEl.id);
        if (instance?.windowEl !== windowEl)
            return;

        const { options, returnFocusTo } = instance;
        if (options.canClose?.() === false)
            return;

        instances.delete(options.id);
        window.qBittorrent.Responsive.removeLayer(windowEl);
        options.onClose?.();
        keepOnScreen.unobserve(windowEl);
        // Firefox can crash when the focus moves on from a removed frame
        if (windowEl.contains(document.activeElement))
            document.activeElement.blur();
        windowEl.remove();
        updateOverlay();
        for (const other of instances.values()) {
            if (windowEl.contains(other.returnFocusTo[0]))
                other.returnFocusTo = returnFocusTo;
        }
        if (!isNotification(instance)) {
            if (document.activeElement === document.body) {
                for (const element of returnFocusTo)
                    element?.focus({ preventScroll: true });
            }
            const nextInstance = [...instances.values()].findLast((other) => !isNotification(other) && !isCovered(other));
            if (nextInstance !== undefined) {
                focus(nextInstance);
                if (document.activeElement === document.body)
                    takeFocus(nextInstance);
            }
        }
        options.onCloseComplete?.();
    };

    document.getElementById("desktop").addEventListener("mousedown", (event) => {
        const windowEl = event.target.closest(".window");
        if (windowEl === null)
            blur();
        else
            focus(instances.get(windowEl.id));
    }, true);

    document.getElementById("modalOverlay").addEventListener("click", (event) => {
        const { options, windowEl } = [...instances.values()].findLast(isModal);
        if (options.modalOverlayClose !== false)
            close(windowEl);
    });

    return exports();
})();
Object.freeze(window.qBittorrent.Windows);
