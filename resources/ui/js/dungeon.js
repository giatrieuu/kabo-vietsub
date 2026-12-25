        // 原生未覆盖全部失败路径；未收到结果时仍可请求停止。
        let dungeonJumpState = 'idle';
        function setDungeonJumpState(state) {
            dungeonJumpState = state;
            document.getElementById('dungeon-layer-input').disabled = state !== 'idle';
            document.getElementById('dungeon-jump-btn').disabled = state !== 'idle';
            document.getElementById('dungeon-stop-btn').disabled = state !== 'requested';
        }

        function startDungeonJump() {
            if (dungeonJumpState !== 'idle') return;
            const input = document.getElementById('dungeon-layer-input');
            const targetLayer = input.valueAsNumber;
            if (!Number.isInteger(targetLayer) || !input.validity.valid) {
                updateDungeonStatus('Vui lòng nhập số tầng nguyên từ ' + input.min + '–' + input.max, 'error');
                return;
            }
            if (!window.chrome || !window.chrome.webview || !window.chrome.webview.postMessage) {
                updateDungeonStatus('Môi trường hiện tại không thể gửi yêu cầu nhảy tầng', 'error');
                return;
            }
            setDungeonJumpState('requested');
            updateDungeonStatus('Đang gửi yêu cầu nhảy đến tầng ' + targetLayer + '…', 'info');
            try {
                window.chrome.webview.postMessage({ type: 'dungeon_jump_start', targetLayer });
            } catch (error) {
                setDungeonJumpState('idle');
                updateDungeonStatus('Không thể gửi yêu cầu nhảy tầng', 'error');
            }
        }

        function stopDungeonJump() {
            if (dungeonJumpState !== 'requested') return;
            setDungeonJumpState('stopping');
            updateDungeonStatus('Đang gửi yêu cầu dừng nhảy tầng…', 'info');
            try {
                window.chrome.webview.postMessage({ type: 'dungeon_jump_stop' });
            } catch (error) {
                setDungeonJumpState('requested');
                updateDungeonStatus('Không thể gửi yêu cầu dừng', 'error');
            }
        }

        function updateDungeonStatus(text, type) {
            const status = document.getElementById('dungeon-status-text');
            status.textContent = text;
            status.style.color = type === 'error' ? '#c62828' : type === 'success' ? '#2e7d32' : 'var(--color-text-secondary)';
        }

        window.updateDungeonJumpStatus = function(text, phase) {
            if (phase === 'completed') {
                setDungeonJumpState('idle');
                updateDungeonStatus(text || 'Nhảy tầng hoàn tất', 'success');
                return;
            }
            if (phase === 'failed') {
                setDungeonJumpState('idle');
                updateDungeonStatus(text || 'Nhảy tầng phó bản: Khởi động thất bại', 'error');
                return;
            }
            if (phase === 'stopped' || phase === 'idle') {
                setDungeonJumpState('idle');
                updateDungeonStatus(text || 'Nhảy tầng phó bản: Đã dừng', 'info');
                return;
            }
            if (phase === 'running') {
                setDungeonJumpState('requested');
                updateDungeonStatus(text, 'info');
                return;
            }
            if (dungeonJumpState === 'stopping' && text === 'Nhảy tầng phó bản: Đã dừng') {
                setDungeonJumpState('idle');
                updateDungeonStatus(text, 'info');
            } else if (text === 'Nhảy tầng phó bản: Khởi động thất bại') {
                setDungeonJumpState('idle');
                updateDungeonStatus(text, 'error');
            } else if (text === 'Nhảy tầng phó bản: Đang hoàn tất, vui lòng xác nhận lại sau') {
                setDungeonJumpState('requested');
                updateDungeonStatus(text, 'info');
            } else if (dungeonJumpState === 'requested' && text.startsWith('Nhảy tầng phó bản: Chuẩn bị nhảy')) {
                updateDungeonStatus(text + ' Nếu chưa thấy kết quả có thể bấm Dừng.', 'info');
            }
        };
