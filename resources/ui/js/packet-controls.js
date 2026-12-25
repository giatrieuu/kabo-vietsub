        // 封包窗口显示/隐藏功能
        var packetWindow = document.getElementById('packet-window');
        var togglePacketBtn = document.getElementById('toggle-packet-window');
        var closePacketBtn = document.getElementById('close-packet-window');
        var closePacketWindowTimer = null;

        function closePacketWindow() {
            if (closePacketWindowTimer) {
                clearTimeout(closePacketWindowTimer);
                closePacketWindowTimer = null;
            }
            packetWindow.style.opacity = '0';
            // 等淡出动画结束后再隐藏窗口并通知宿主。
            closePacketWindowTimer = setTimeout(function() {
                closePacketWindowTimer = null;
                packetWindow.style.display = 'none';
                togglePacketBtn.textContent = 'Xem gói tin';
                if (window.chrome && window.chrome.webview) {
                    window.chrome.webview.postMessage({
                        type: 'packet_window_visible',
                        visible: false
                    });
                }
            }, 200);
            packetWindow.style.transform = 'translateY(0)';
        }

        // 显示/隐藏封包窗口
        if (togglePacketBtn) {
            togglePacketBtn.addEventListener('click', function() {
                if (packetWindow.style.display === 'none' || packetWindow.style.display === '' || closePacketWindowTimer) {
                    if (closePacketWindowTimer) {
                        clearTimeout(closePacketWindowTimer);
                        closePacketWindowTimer = null;
                    }
                    // 显示窗口
                    packetWindow.style.display = 'block';
                    // 添加动画效果
                    setTimeout(function() {
                        packetWindow.style.opacity = '1';
                        packetWindow.style.transform = 'translateY(0)';
                        // 获取窗口位置和大小（取整，避免高 DPI/缩放小数导致 C++ TryParseUInt32 解析为 0）
                        var rect = packetWindow.getBoundingClientRect();
                        // 发送postMessage通知C++端弹窗显示
                        if (window.chrome && window.chrome.webview) {
                            window.chrome.webview.postMessage({
                                type: 'packet_window_visible',
                                visible: true,
                                left: Math.max(0, Math.round(rect.left)),
                                top: Math.max(0, Math.round(rect.top)),
                                width: Math.max(0, Math.round(rect.width)),
                                height: Math.max(0, Math.round(rect.height))
                            });
                        }
                    }, 10);
                    // 更改按钮文本
                    togglePacketBtn.textContent = 'Đóng';
                } else {
                    closePacketWindow();
                }
            });
        }

        // 关闭封包窗口
        if (closePacketBtn) {
            closePacketBtn.addEventListener('click', closePacketWindow);
        }

        // 变速功能实现
        var speedSlider = document.getElementById('speed-slider');
        var speedValue = document.getElementById('speed-value');

        if (speedSlider) {
            speedSlider.addEventListener('input', function() {
                var val = parseFloat(this.value).toFixed(1);
                speedValue.textContent = val + 'X';

                // 缓动特效：这里可以添加一些UI上的视觉反馈，比如改变阴影或颜色深度
                speedValue.style.transform = 'scale(1.1)';
                setTimeout(() => {
                    speedValue.style.transform = 'scale(1)';
                }, 100);

                if (window.chrome && window.chrome.webview) {
                    window.chrome.webview.postMessage({
                        type: 'set_speed',
                        speed: parseFloat(val)
                    });
                }
            });
        }

        // 自动回血功能实现
        window.toggleAutoHeal = function(enabled) {
            if (window.chrome && window.chrome.webview) {
                window.chrome.webview.postMessage({
                    type: 'toggle_auto_heal',
                    enabled: enabled
                });
            }
        };

        // 万妖盛会 / 八卦灵盘共用自动战斗功能实现
        window.toggleBattleSixAutoBattle = function(enabled) {
            if (window.chrome && window.chrome.webview) {
                window.chrome.webview.postMessage({
                    type: 'battlesix_set_auto_battle',
                    enabled: enabled
                });
            }
        };

        // 屏蔽战斗功能实现
        window.toggleBlockBattle = function(enabled) {
            if (window.chrome && window.chrome.webview) {
                window.chrome.webview.postMessage({
                    type: 'set_block_battle',
                    enabled: enabled
                });
            }
        };

        // 自动回家功能实现
        window.toggleAutoGoHome = function(enabled) {
            if (window.chrome && window.chrome.webview) {
                window.chrome.webview.postMessage({
                    type: 'set_auto_go_home',
                    enabled: enabled
                });
            }
        };

        // 封包列表功能实现
        var packetList = document.getElementById('packet-list');
        var packetHexInput = document.getElementById('packet-hex-input');
        var sendPacketBtn = document.getElementById('send-packet-btn');
        var startInterceptBtn = document.getElementById('start-intercept');
        var stopInterceptBtn = document.getElementById('stop-intercept');
        var interceptSendCb = document.getElementById('intercept-send');
        var interceptReceiveCb = document.getElementById('intercept-receive');
        var clearAllBtn = document.getElementById('clear-all-packets');
        var deleteSelectedBtn = document.getElementById('delete-selected-packets');

        // 点击列表项时的选中效果和数据填充
        if (packetList) {
            packetList.addEventListener('click', function(e) {
                var pListItems = document.getElementById('packet-list-items');
                if (!pListItems || packetDeletePending) return;

                var clickedItem = e.target.closest('.packet-item');
                if (!clickedItem || !pListItems.contains(clickedItem)) return;

                // 只改上一个选中行：旧实现遍历全部行逐个 remove class，行数一多就是 O(n)。
                var previous = pListItems.querySelector('.packet-item.selected');
                if (previous && previous !== clickedItem) {
                    previous.classList.remove('selected');
                }
                clickedItem.classList.add('selected');

                // hex 直接从行内文本读，不再每行额外存一份 data-hex 属性
                // （2 万行时那是双份内存）。
                var hexCell = clickedItem.querySelector('.packet-hex');
                if (packetHexInput && hexCell) {
                    packetHexInput.value = hexCell.textContent;
                }
            });
        }

        // 发送封包功能
        if (sendPacketBtn) {
            console.log('[Debug] Đã tìm thấy nút gửi, gắn trình lắng nghe sự kiện');
            sendPacketBtn.addEventListener('click', function(e) {
                console.log('[Debug] Đã nhấn nút gửi');
                e.preventDefault();
                var hexData = packetHexInput ? packetHexInput.value : '';
                console.log('[Debug] Dữ liệu gói tin: ' + hexData);
                if (!hexData.trim()) {
                    window.updateHelperText('Vui lòng nhập dữ liệu gói tin cần gửi');
                    return;
                }
                // 发送postMessage通知C++端发送封包
                if (window.chrome && window.chrome.webview) {
                    console.log('[Debug] Gửi postMessage sang phía C++');
                    window.chrome.webview.postMessage({
                        type: 'send_packet',
                        hex: hexData
                    });
                    // 显示发送提示（C++端会处理实际发送结果）
                    window.updateHelperText('Đã gửi gói tin');
                } else {
                    console.log('[Debug] window.chrome.webview không tồn tại');
                }
            });
        } else {
            console.log('[Debug] Không tìm thấy nút gửi');
        }

        // 使用真实选中行的 0 基下标；等待原生重建，避免再用旧下标。
        if (deleteSelectedBtn) {
            deleteSelectedBtn.addEventListener('click', function() {
                if (packetDeletePending) return;
                const selected = document.querySelector('#packet-list-items .packet-item.selected');
                const index = selected ? Number(selected.dataset.index) : -1;
                if (!Number.isSafeInteger(index) || index < 0) {
                    window.updateHelperText('Vui lòng chọn gói tin cần xóa trước');
                    return;
                }
                if (!window.chrome || !window.chrome.webview || !window.chrome.webview.postMessage) {
                    window.updateHelperText('Môi trường hiện tại không thể xóa gói tin');
                    return;
                }
                setPacketDeletePending(true);
                try {
                    window.chrome.webview.postMessage({ type: 'delete_selected_packets', indices: [index] });
                } catch (error) {
                    setPacketDeletePending(false);
                    window.updateHelperText('Không thể gửi yêu cầu xóa gói tin');
                }
            });
        }

        // 开始拦截按钮
        if (startInterceptBtn) {
            startInterceptBtn.addEventListener('click', function() {
                // 发送postMessage通知C++端开始拦截
                if (window.chrome && window.chrome.webview) {
                    window.chrome.webview.postMessage('start_intercept');
                }

                // 更新按钮状态
                startInterceptBtn.style.background = 'var(--color-background)';
                startInterceptBtn.style.color = 'var(--color-text-primary)';
                startInterceptBtn.style.borderColor = 'var(--color-border)';
                startInterceptBtn.disabled = true;

                stopInterceptBtn.style.background = 'var(--color-primary)';
                stopInterceptBtn.style.color = 'white';
                stopInterceptBtn.style.borderColor = 'var(--color-primary)';
                stopInterceptBtn.disabled = false;
            });
        }

        // 停止拦截按钮
        if (stopInterceptBtn) {
            stopInterceptBtn.addEventListener('click', function() {
                // 发送postMessage通知C++端停止拦截
                if (window.chrome && window.chrome.webview) {
                    window.chrome.webview.postMessage('stop_intercept');
                }

                // 更新按钮状态
                stopInterceptBtn.style.background = 'var(--color-background)';
                stopInterceptBtn.style.color = 'var(--color-text-primary)';
                stopInterceptBtn.style.borderColor = 'var(--color-border)';
                stopInterceptBtn.disabled = true;

                startInterceptBtn.style.background = 'var(--color-primary)';
                startInterceptBtn.style.color = 'white';
                startInterceptBtn.style.borderColor = 'var(--color-primary)';
                startInterceptBtn.disabled = false;
            });
        }

        // 拦截类型复选框
        if (interceptSendCb && interceptReceiveCb) {
            interceptSendCb.addEventListener('change', function() {
                updateInterceptType();
            });

            interceptReceiveCb.addEventListener('change', function() {
                updateInterceptType();
            });
        }

        // 更新拦截类型函数
        function updateInterceptType() {
            if (interceptSendCb && interceptReceiveCb) {
                // 发送postMessage通知C++端更新拦截类型
                if (window.chrome && window.chrome.webview) {
                    window.chrome.webview.postMessage({
                        type: 'set_intercept_type',
                        send: interceptSendCb.checked,
                        recv: interceptReceiveCb.checked
                    });
                }
            }
        }

        // 原生清空没有重建回执；提交后清空捕获视图，保留发送草稿。
        if (clearAllBtn) {
            clearAllBtn.addEventListener('click', function() {
                if (packetDeletePending || !window.chrome?.webview?.postMessage) return;
                try {
                    window.chrome.webview.postMessage('clear_packets');
                } catch (error) {
                    window.updateHelperText('Không thể gửi yêu cầu xóa toàn bộ gói tin');
                    return;
                }
                document.getElementById('packet-list-items').replaceChildren();
                window.updatePacketCount(0);
            });
        }

        // 更新封包计数函数
        window.updatePacketCount = function(count) {
            var countElement = document.getElementById('packet-count');
            var packetListItems = document.getElementById('packet-list-items');
            if (countElement) {
                if (count !== undefined) {
                    countElement.textContent = count;
                } else {
                    var packetCount = packetListItems ? packetListItems.children.length : 0;
                    countElement.textContent = packetCount;
                }
            }
        };

        // ==================== 劫持功能实现 ====================
        var hijackSendCb = document.getElementById('hijack-send');
        var hijackRecvCb = document.getElementById('hijack-recv');
        var hijackPatternInput = document.getElementById('hijack-pattern');
        var hijackReplaceInput = document.getElementById('hijack-replace');
        var hijackTypeSelect = document.getElementById('hijack-type');

        // 自动劫持功能 - 当复选框状态改变时自动发送劫持设置
        function sendHijackSettings() {
            var pattern = hijackPatternInput ? hijackPatternInput.value.trim() : '';
            var replace = hijackReplaceInput ? hijackReplaceInput.value.trim() : '';
            var isSend = hijackSendCb ? hijackSendCb.checked : true;
            var isRecv = hijackRecvCb ? hijackRecvCb.checked : true;
            var hijackType = hijackTypeSelect ? hijackTypeSelect.value : 'block';

            // 如果没有检测文本，则清空劫持规则（以前是直接 return，
            // 规则会一直留在后台，删掉内容等于没删）
            if (!pattern) {
                if (window.chrome && window.chrome.webview) {
                    window.chrome.webview.postMessage('clear_hijack_rules');
                }
                return;
            }

            // 如果是替换模式但没有替换文本，同样清空规则（留着旧规则会误伤）
            if (hijackType === 'replace' && !replace) {
                if (window.chrome && window.chrome.webview) {
                    window.chrome.webview.postMessage('clear_hijack_rules');
                }
                return;
            }

            // 如果两个复选框都没有选中，则清空劫持规则
            if (!isSend && !isRecv) {
                if (window.chrome && window.chrome.webview) {
                    window.chrome.webview.postMessage('clear_hijack_rules');
                }
                return;
            }

            // 发送劫持规则
            if (window.chrome && window.chrome.webview) {
                window.chrome.webview.postMessage({
                    type: 'add_hijack_rule',
                    rule: {
                        isSend: isSend,
                        isRecv: isRecv,
                        isBlock: (hijackType === 'block'),
                        pattern: pattern,
                        replace: replace
                    }
                });
            }
        }

        // 为复选框添加 change 事件监听器
        if (hijackSendCb) {
            hijackSendCb.addEventListener('change', sendHijackSettings);
        }

        if (hijackRecvCb) {
            hijackRecvCb.addEventListener('change', sendHijackSettings);
        }

        // 为输入框添加 input 事件监听器，实时更新劫持设置
        if (hijackPatternInput) {
            hijackPatternInput.addEventListener('input', sendHijackSettings);
        }

        if (hijackReplaceInput) {
            hijackReplaceInput.addEventListener('input', sendHijackSettings);
        }

        // 为劫持类型选择框添加 change 事件监听器
        if (hijackTypeSelect) {
            hijackTypeSelect.addEventListener('change', sendHijackSettings);
        }

        // ==================== 保存/载入封包功能实现 ====================
        var savePacketsBtn = document.getElementById('save-packets');
        var loadPacketsBtn = document.getElementById('load-packets');
        var sendAllPacketsBtn = document.getElementById('start-send');

        // 保存封包
        if (savePacketsBtn) {
            savePacketsBtn.addEventListener('click', function() {
                if (window.chrome && window.chrome.webview) {
                    // 直接通知C++端打开保存对话框
                    window.chrome.webview.postMessage({
                        type: 'save_packet_list'
                    });
                }
            });
        }

        // 载入封包
        if (loadPacketsBtn) {
            loadPacketsBtn.addEventListener('click', function() {
                if (window.chrome && window.chrome.webview) {
                    // 直接通知C++端打开载入对话框
                    window.chrome.webview.postMessage({
                        type: 'load_packet_list'
                    });
                }
            });
        }

        // 自动发送所有封包
        if (sendAllPacketsBtn) {
            sendAllPacketsBtn.addEventListener('click', function() {
                // 获取发送设置
                var sendCountInput = document.getElementById('send-count');
                var sendDelayInput = document.getElementById('send-delay');
                var parsedCount = sendCountInput ? parseInt(sendCountInput.value, 10) : NaN;
                var sendCount = Number.isNaN(parsedCount) ? 1 : Math.max(1, parsedCount);
                var parsedDelay = sendDelayInput ? parseInt(sendDelayInput.value, 10) : NaN;
                var sendDelay = Number.isNaN(parsedDelay) ? 300 : Math.max(0, parsedDelay);

                // 发送配置到C++端
                if (window.chrome && window.chrome.webview) {
                    window.chrome.webview.postMessage({
                        type: 'send_all_packets',
                        sendCount: sendCount,
                        sendDelay: sendDelay
                    });
                }
            });
        }

        // 停止发送封包
        var stopSendBtn = document.getElementById('stop-send');
        if (stopSendBtn) {
            stopSendBtn.addEventListener('click', function() {
                // 通知C++端停止发送
                if (window.chrome && window.chrome.webview) {
                    window.chrome.webview.postMessage({
                        type: 'stop_send'
                    });
                }
            });
        }

        // 监听来自C++的消息，用于添加封包
        if (window.chrome && window.chrome.webview) {
            window.chrome.webview.addEventListener('message', function(event) {
                if (event.data && typeof event.data === 'object' && event.data.type === 'add_packet') {
                    addPacketToUI(event.data.index, event.data.direction, event.data.hex, event.data.time, event.data.label || '');
                }
            });
        }

        // 初始页面加载时，触发第一个标签页的动画
        window.onload = function() {
            console.log('[UI] Page loaded, checking window functions...');
            console.log('[UI] window.updateBattleUI:', typeof window.updateBattleUI);
            console.log('[UI] window.addBattleData:', typeof window.addBattleData);

            var activeTab = document.querySelector('.tab-content.active');
            if (activeTab) {
                reanimateTabContent(activeTab);
            }
        };
