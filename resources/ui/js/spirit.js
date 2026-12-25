        // ============================================
        // 精魄赠送系统功能
        // ============================================

        // 精魄系统状态
        let spiritState = {
            dailyOut: 0,
            weeklyOut: 0,
            spiritList: [],
            selectedSpirit: null,
            lastRecordType: 0
        };
        let spiritVerification = null;
        let spiritPendingGift = null;
        let spiritSending = false;
        let spiritRequestTimer = null;
        const SPIRIT_REQUEST_TIMEOUT_MS = 15000;

        function clearSpiritRequestTimer() {
            if (spiritRequestTimer) {
                clearTimeout(spiritRequestTimer);
                spiritRequestTimer = null;
            }
        }

        function armSpiritRequestTimeout(timeoutMessage) {
            clearSpiritRequestTimer();
            spiritRequestTimer = setTimeout(function() {
                spiritRequestTimer = null;
                if (!spiritVerification && !spiritSending) return;
                spiritVerification = null;
                spiritSending = false;
                updateSpiritGiftButton();
                updateSpiritStatus(timeoutMessage, 'error');
            }, SPIRIT_REQUEST_TIMEOUT_MS);
        }

        function updateSpiritGiftButton() {
            const btn = document.getElementById('spirit-gift-btn');
            if (btn) btn.disabled = Boolean(spiritVerification || spiritPendingGift || spiritSending);
        }

        function getSpiritRecipientId() {
            const value = document.getElementById('spirit-friend-id').value.trim();
            const MAX_PLAYER_ID = 4294967295;
            const id = Number(value);
            return /^\d+$/.test(value) && id > 0 && id <= MAX_PLAYER_ID ? id : 0;
        }

        function isSpiritGiftCurrent(gift) {
            return getSpiritRecipientId() === gift.friendId &&
                spiritState.selectedSpirit?.eggId === gift.eggId &&
                spiritState.dailyOut > 0 && spiritState.weeklyOut > 0;
        }

        function getSpiritDisplayName(spirit) {
            if (!spirit) {
                return 'Tinh Phách chưa rõ';
            }
            const name = spirit.name || ('ID Yêu quái ' + spirit.eggIid);
            return 'Tinh Phách ' + name;
        }

        function getSpiritTypeName(type) {
            return type === 1 ? 'Thường' : type === 2 ? 'Hiếm' : 'Đặc biệt';
        }

        function getSpiritCharacterName(spirit) {
            if (!spirit) {
                return 'Tính cách chưa rõ';
            }
            return spirit.characterName || (spirit.character > 0 ? ('Tính cách ' + spirit.character) : 'Tính cách chưa rõ');
        }

        function formatSpiritDate(ts) {
            if (!ts) {
                return 'Chưa rõ ngày';
            }
            const date = new Date(ts * 1000);
            if (Number.isNaN(date.getTime())) {
                return 'Chưa rõ ngày';
            }
            return date.getFullYear() + '-' +
                String(date.getMonth() + 1).padStart(2, '0') + '-' +
                String(date.getDate()).padStart(2, '0');
        }

        function getSpiritSkillSummary(spirit) {
            if (!spirit || !Array.isArray(spirit.skillNames) || !spirit.skillNames.length) {
                return 'Không có kỹ năng';
            }
            return spirit.skillNames.slice(0, 3).join(' / ');
        }

        function getSpiritSelectedSummary(spirit) {
            if (!spirit) {
                return 'Không';
            }
            return getSpiritDisplayName(spirit) + ' | ' +
                getSpiritTypeName(spirit.eggType) + ' | ' +
                (spirit.elemName || 'Hệ chưa rõ') + ' | ' +
                getSpiritCharacterName(spirit) + ' | ' +
                formatSpiritDate(spirit.bornTime) + ' | ' +
                getSpiritSkillSummary(spirit);
        }

        function getSpiritHistoryNameById(spiritId) {
            const matched = spiritState.spiritList.find(spirit => spirit.eggIid === spiritId);
            return matched && matched.name ? matched.name : ('ID:' + spiritId);
        }

        function escapeSpiritHtml(text) {
            return String(text == null ? '' : text)
                .replace(/&/g, '&amp;')
                .replace(/</g, '&lt;')
                .replace(/>/g, '&gt;')
                .replace(/"/g, '&quot;')
                .replace(/'/g, '&#39;');
        }

        function renderSpiritRecord(text, title) {
            const panel = document.getElementById('spirit-record-panel');
            const titleEl = document.getElementById('spirit-record-title');
            if (titleEl) {
                titleEl.textContent = title || 'Bảng lịch sử';
            }
            if (panel) {
                panel.textContent = text || 'Chưa có lịch sử';
                panel.scrollTop = 0;
            }
        }

        function requestSpiritOpenUi() {
            if (window.chrome && window.chrome.webview && window.chrome.webview.postMessage) {
                window.chrome.webview.postMessage({
                    type: 'spiritCollect',
                    action: 'open_ui'
                });
            }
        }

        function requestSpiritList() {
            if (window.chrome && window.chrome.webview && window.chrome.webview.postMessage) {
                window.chrome.webview.postMessage({
                    type: 'spiritCollect',
                    action: 'getSpirits'
                });
            }
        }

        function refreshSpiritPanel() {
            clearSpiritRequestTimer();
            if (spiritVerification || spiritSending) {
                spiritVerification = null;
                spiritSending = false;
                updateSpiritGiftButton();
            }
            updateSpiritStatus('Đang làm mới dữ liệu Tinh Phách...', 'info');
            requestSpiritOpenUi();
            setTimeout(function() {
                requestSpiritList();
            }, 80);
        }

        // 获取精魄列表
        function getSpiritList() {
            updateSpiritStatus('Đang tải danh sách Tinh Phách...', 'info');
            requestSpiritList();
        }

        // 显示精魄列表
        function renderSpiritList() {
            const container = document.getElementById('spirit-list');
            if (!container) return;

            if (!spiritState.spiritList.length) {
                spiritState.selectedSpirit = null;
                document.getElementById('spirit-selected').textContent = 'Không';
                container.innerHTML = '<div class="spirit-list-empty">Chưa có Tinh Phách</div>';
                return;
            }

            if (spiritState.selectedSpirit) {
                const selected = spiritState.spiritList.find(spirit => spirit.eggId === spiritState.selectedSpirit.eggId);
                spiritState.selectedSpirit = selected || null;
            }

            document.getElementById('spirit-selected').textContent = getSpiritSelectedSummary(spiritState.selectedSpirit);

            let html = '<div class="spirit-list-grid">';
            spiritState.spiritList.forEach(spirit => {
                const isSelected = spiritState.selectedSpirit && spiritState.selectedSpirit.eggId === spirit.eggId;
                html += '<div class="spirit-item' + (isSelected ? ' selected' : '') + '" onclick="selectSpirit(' + spirit.eggId + ')" title="' + escapeSpiritHtml(getSpiritSkillSummary(spirit)) + '">' +
                    '<div class="spirit-item-top">' +
                        '<span class="spirit-item-name">' + escapeSpiritHtml(getSpiritDisplayName(spirit)) + '</span>' +
                        '<span class="spirit-item-tag">#' + spirit.eggId + '</span>' +
                        '<div class="spirit-item-chips">' +
                            '<span class="spirit-mini-chip">' + escapeSpiritHtml(getSpiritTypeName(spirit.eggType)) + '</span>' +
                            '<span class="spirit-mini-chip">' + escapeSpiritHtml(spirit.elemName || 'Hệ chưa rõ') + '</span>' +
                            '<span class="spirit-mini-chip">' + escapeSpiritHtml(getSpiritCharacterName(spirit)) + '</span>' +
                        '</div>' +
                    '</div>' +
                '</div>';
            });
            html += '</div>';
            container.innerHTML = html;
        }

        // 选择精魄
        function selectSpirit(eggId) {
            const spirit = spiritState.spiritList.find(s => s.eggId === eggId);
            if (spirit) {
                spiritState.selectedSpirit = spirit;
                document.getElementById('spirit-selected').textContent = getSpiritSelectedSummary(spirit);
                renderSpiritList();
            }
        }

        // 验证并赠送精魄
        function verifyAndSendSpirit() {
            if (spiritVerification || spiritPendingGift || spiritSending) return;
            const friendId = getSpiritRecipientId();
            if (!friendId) {
                updateSpiritStatus('Vui lòng nhập ID Kabo hợp lệ (chỉ gồm chữ số)', 'error');
                return;
            }
            const selected = spiritState.selectedSpirit;
            if (!selected) {
                updateSpiritStatus('Vui lòng chọn Tinh Phách cần tặng trước', 'error');
                return;
            }
            if (spiritState.dailyOut <= 0 || spiritState.weeklyOut <= 0) {
                updateSpiritStatus(spiritState.dailyOut <= 0 ? 'Đã hết lượt tặng hôm nay' : 'Đã hết lượt tặng tuần này', 'error');
                return;
            }
            if (!window.chrome?.webview?.postMessage) {
                updateSpiritStatus('Môi trường hiện tại không thể xác minh người chơi', 'error');
                return;
            }
            // 原生确认仅返回姓名，不能同时等待两个未关联的验证请求。
            spiritVerification = { friendId, eggId: selected.eggId, spiritName: getSpiritDisplayName(selected) };
            updateSpiritGiftButton();
            armSpiritRequestTimeout('Xác minh người chơi quá thời gian chờ, vui lòng thử lại');
            updateSpiritStatus('Đang xác minh thông tin người chơi…', 'info');
            try {
                window.chrome.webview.postMessage({ type: 'spiritCollect', action: 'verifyPlayer', friendId });
            } catch (error) {
                clearSpiritRequestTimer();
                spiritVerification = null;
                updateSpiritGiftButton();
                updateSpiritStatus('Không thể gửi yêu cầu xác minh người chơi', 'error');
            }
        }

        // 获取历史记录
        function getSpiritRecord(type) {
            spiritState.lastRecordType = type;
            updateSpiritStatus('Đang tải lịch sử ' + (type === 1 ? 'tặng' : 'nhận') + '...', 'info');
            renderSpiritRecord('Đang tải lịch sử ' + (type === 1 ? 'tặng' : 'nhận') + '...', type === 1 ? 'Lịch sử tặng' : 'Lịch sử nhận');
            if (window.chrome && window.chrome.webview && window.chrome.webview.postMessage) {
                window.chrome.webview.postMessage({
                    type: 'spiritCollect',
                    action: 'history',
                    recordType: type
                });
            }
        }

        // 更新精魄系统状态显示
        function updateSpiritStatus(text, type) {
            const statusEl = document.getElementById('spirit-status');
            if (statusEl) {
                statusEl.textContent = text;
                statusEl.style.color = type === 'error' ? '#c62828' : type === 'success' ? '#2e7d32' : 'var(--color-text-tertiary)';
            }
        }

        function hideSpiritConfirmDialog() {
            const overlay = document.getElementById('spirit-confirm-overlay');
            if (overlay) {
                overlay.classList.remove('show');
            }
            if (window.chrome && window.chrome.webview) {
                window.chrome.webview.postMessage({ type: 'spirit-confirm-dialog-hide' });
            }
            spiritPendingGift = null;
            updateSpiritGiftButton();
        }

        function showSpiritConfirmDialog(playerName, gift) {
            const overlay = document.getElementById('spirit-confirm-overlay');
            const messageEl = document.getElementById('spirit-confirm-message');
            const confirmBtn = document.getElementById('spirit-confirm-accept');
            const cancelBtn = document.getElementById('spirit-confirm-cancel');
            spiritPendingGift = gift;
            updateSpiritGiftButton();
            if (window.chrome && window.chrome.webview && window.chrome.webview.postMessage) {
                window.chrome.webview.postMessage({ type: 'spirit-confirm-dialog-show' });
            }
            messageEl.textContent = 'Bạn có chắc muốn tặng [' + gift.spiritName + '] cho [' + playerName + '] (ID Kabo ' + gift.friendId + ') không?';

            cancelBtn.onclick = function() {
                hideSpiritConfirmDialog();
                updateSpiritStatus('Đã hủy tặng', 'info');
            };
            overlay.onclick = function(event) {
                if (event.target === overlay) {
                    hideSpiritConfirmDialog();
                    updateSpiritStatus('Đã hủy tặng', 'info');
                }
            };

            confirmBtn.onclick = function() {
                if (spiritPendingGift !== gift) return;
                if (!isSpiritGiftCurrent(gift)) {
                    hideSpiritConfirmDialog();
                    updateSpiritStatus('Người nhận, Tinh Phách hoặc số lượt còn lại đã thay đổi, vui lòng xác minh lại', 'error');
                    return;
                }
                spiritSending = true;
                hideSpiritConfirmDialog();
                armSpiritRequestTimeout('Tặng Tinh Phách quá thời gian chờ phản hồi, vui lòng làm mới kiểm tra');
                try {
                    window.chrome.webview.postMessage({ type: 'spiritCollect', action: 'sendSpirit', friendId: gift.friendId, eggId: gift.eggId });
                    updateSpiritStatus('Đang gửi Tinh Phách…', 'info');
                } catch (error) {
                    clearSpiritRequestTimer();
                    spiritSending = false;
                    updateSpiritGiftButton();
                    updateSpiritStatus('Không thể gửi yêu cầu tặng Tinh Phách', 'error');
                }
            };

            updateSpiritStatus('Xác minh người chơi thành công, vui lòng xác nhận người nhận', 'info');
            overlay.classList.add('show');
        }

        // 接收C++发送的精魄系统数据
        window.handleSpiritCollectData = function(data) {
            switch(data.type) {
                case 'spiritState':
                    spiritState.dailyOut = data.data.dOut;
                    spiritState.weeklyOut = data.data.wOut;
                    document.getElementById('spirit-daily-out').textContent = data.data.dOut;
                    document.getElementById('spirit-weekly-out').textContent = data.data.wOut;
                    updateSpiritStatus('Đã cập nhật trạng thái tặng', 'success');
                    break;
                case 'spiritList':
                    spiritState.spiritList = data.data || [];
                    renderSpiritList();
                    updateSpiritStatus('Đã tải ' + spiritState.spiritList.length + ' Tinh Phách', 'success');
                    break;
                case 'confirm': {
                    const gift = spiritVerification;
                    if (!gift) break;
                    clearSpiritRequestTimer();
                    spiritVerification = null;
                    updateSpiritGiftButton();
                    if (!isSpiritGiftCurrent(gift) || typeof data.playerName !== 'string' || !data.playerName.trim()) {
                        updateSpiritStatus('Thông tin người chơi hoặc Tinh Phách đã thay đổi hoặc không hợp lệ, vui lòng xác minh lại', 'error');
                        break;
                    }
                    showSpiritConfirmDialog(data.playerName, gift);
                    break;
                }
                case 'alert':
                    if (!spiritVerification && !spiritSending) break;
                    clearSpiritRequestTimer();
                    spiritVerification = null;
                    spiritSending = false;
                    updateSpiritGiftButton();
                    updateSpiritStatus(data.message, 'error');
                    break;
                case 'history':
                    if (data.recordType !== spiritState.lastRecordType) break;
                    let recordText = data.recordType === 1 ? 'Lịch sử tặng:\n' : 'Lịch sử nhận:\n';
                    if (data.json) {
                        try {
                            const recordList = JSON.parse(data.json);
                            if (Array.isArray(recordList) && recordList.length > 0) {
                                recordList.forEach(item => {
                                    if (Array.isArray(item) && item.length >= 5) {
                                        const date = new Date(item[3] * 1000);
                                        const dateText = String(date.getDate()).padStart(2, '0') + '/' + String(date.getMonth() + 1).padStart(2, '0') + '/' + date.getFullYear();
                                        const spiritName = getSpiritHistoryNameById(item[2]);
                                        if (item[4] === 2) {
                                            recordText += '[' + dateText + '] [' + item[1] + '] đã tặng bạn 1 [Tinh Phách ' + spiritName + ']\n';
                                        } else {
                                            recordText += '[' + dateText + '] Bạn đã tặng [' + item[1] + '] 1 [Tinh Phách ' + spiritName + ']\n';
                                        }
                                    }
                                });
                            } else {
                                recordText += 'Chưa có lịch sử';
                            }
                        } catch (e) {
                            recordText += data.json;
                        }
                    } else {
                        recordText += 'Chưa có lịch sử';
                    }
                    renderSpiritRecord(recordText, data.recordType === 1 ? 'Lịch sử tặng' : 'Lịch sử nhận');
                    updateSpiritStatus('Đã hiển thị lịch sử', 'success');
                    break;
                case 'sendSuccess':
                    if (!spiritSending) break;
                    clearSpiritRequestTimer();
                    spiritSending = false;
                    updateSpiritGiftButton();
                    updateSpiritStatus(data.message || 'Tặng Tinh Phách thành công!', 'success');
                    // 赠送成功后同步刷新每日/每周剩余次数与精魄列表（不覆盖成功提示）
                    setTimeout(() => {
                        requestSpiritOpenUi();
                        setTimeout(() => requestSpiritList(), 120);
                    }, 500);
                    break;
            }
        };
