        // ============== 妖怪背包功能 ==============
        window.currentMonsterData = { monsters: [] };
        window.selectedMonsterIndex = -1;

        function escapeInventoryHtml(value) {
            return String(value == null ? '' : value)
                .replace(/&/g, '&amp;')
                .replace(/</g, '&lt;')
                .replace(/>/g, '&gt;')
                .replace(/"/g, '&quot;')
                .replace(/'/g, '&#39;');
        }

        // 性格名称映射
        const geniusNames = {
            1: 'Cố chấp', 2: 'Bảo thủ', 3: 'Nhút nhát', 4: 'Vui vẻ', 5: 'Dũng cảm',
            6: 'Bình tĩnh', 7: 'Thận trọng', 8: 'Tinh nghịch', 9: 'Cô độc', 10: 'Nghịch ngợm',
            11: 'Nóng nảy', 12: 'Ngây thơ', 13: 'Hiền lành', 14: 'Thận trọng', 15: 'Bốc đồng',
            16: 'Nghiêm túc', 17: 'Thẳng thắn', 18: 'Thực tế', 19: 'Ngại ngùng', 20: 'Bảo thủ'
        };

        const shortAptitudeMap = {
            'Chưa rõ tư chất': 'Chưa rõ',
            'Bình thường': 'Thường',
            'Ngọc thô': 'Ngọc thô',
            'Bách lý thiêu nhất': '1/100',
            'Thiên tải nan phùng': 'Hiếm',
            'Vạn chúng chú mục': 'Cực hiếm',
            'Tuyệt đại yêu vương': 'Yêu vương'
        };

        /**
         * 更新妖怪背包UI
         * @param {Object|string} data - 妖怪数据对象或JSON字符串
         */
        window.updateMonsterUI = function(data) {
            try {
                const monsterData = typeof data === 'string' ? JSON.parse(data) : data;
                if (!monsterData || !Array.isArray(monsterData.monsters) || !monsterData.monsters.every(item => item && typeof item === 'object')) return;
                const previous = window.currentMonsterData.monsters[window.selectedMonsterIndex];
                const index = previous
                    ? (previous.id > 0
                        ? monsterData.monsters.findIndex(item => item.id === previous.id)
                        : (previous.iid > 0 ? monsterData.monsters.findIndex(item => item.iid === previous.iid) : -1))
                    : -1;
                window.currentMonsterData = monsterData;
                window.selectedMonsterIndex = index;
                window.renderMonsterList(monsterData.monsters);
                if (index >= 0) {
                    window.selectMonster(index, false);
                } else {
                    const detail = document.getElementById('monster-detail');
                    if (detail) detail.innerHTML = '<div class="flat-empty">Chọn yêu quái bên trái để xem chi tiết</div>';
                }
            } catch (e) {
                console.error('Phân tích dữ liệu yêu quái thất bại:', e);
            }
        };

        /**
         * 渲染妖怪列表
         */
        window.renderMonsterList = function(monsters) {
            const listContainer = document.getElementById('monster-list');
            const countElement = document.getElementById('monster-count');

            if (!listContainer) return;

            listContainer.innerHTML = '';
            if (!monsters || monsters.length === 0) {
                listContainer.innerHTML = '<div class="flat-empty">Chưa có dữ liệu yêu quái, vui lòng mở Túi Yêu Quái trong game</div>';
                if (countElement) countElement.textContent = '0';
                return;
            }

            if (countElement) countElement.textContent = monsters.length;

            monsters.forEach((monster, index) => {
                                const row = document.createElement('div');
                row.className = 'mb-row' + (window.selectedMonsterIndex === index ? ' is-selected' : '');
                row.onclick = () => window.selectMonster(index);

                // 获取性格名称
                const geniusName = monster.geniusName || geniusNames[monster.geniusType] || 'Cân bằng';

                // 获取资质名称
                const aptitudeName = monster.aptitudeName || 'Chưa rõ';

                // 获取性别名称
                const sexNames = ['Chưa rõ', 'Cái', 'Đực', 'Không'];
                const sexName = sexNames[monster.sex] || 'Chưa rõ';
                const sexColor = monster.sex === 1 ? '#d13438' : (monster.sex === 2 ? '#0078d4' : 'var(--color-text-secondary)');

                // 格式化技能列表 - 显示所有技能，用/分隔
                let skillNames = '';
                if (monster.skills && monster.skills.length > 0) {
                    skillNames = monster.skills.map(s => s.name || ('Kỹ năng ' + s.id)).join(' / ');
                } else {
                    skillNames = 'Không';
                }

                // 判断是否首发
                const isFirst = monster.isfirst === 1;
                const nameStyle = isFirst ? 'color: var(--color-primary); font-weight: 600;' : 'color: var(--color-text-primary);';
                const firstBadge = isFirst ? '<span style="background: var(--color-primary); color: white; padding: 0 2px; border-radius: 2px; font-size: 7px; margin-right: 2px;">Đầu</span>' : '';

                // 系别颜色（兼容越南语与 4399 原始中文系别）
                const elemColor = {
                    'Kim': '#b8860b', 'Mộc': '#2e7d32', 'Thủy': '#1565c0', 'Hỏa': '#d84315', 'Thổ': '#795548',
                    'Yêu': '#7b1fa2', 'Ma': '#4a148c', 'Độc': '#558b2f', 'Thánh': '#b8860b', 'Dực': '#4f86c6',
                    'Lôi': '#c9a227', 'Ảo': '#ab47bc', 'Quái': '#616161', 'Phong': '#00838f', 'Linh': '#00897b',
                    '金': '#b8860b', '木': '#2e7d32', '水': '#1565c0', '火': '#d84315', '土': '#795548',
                    '妖': '#7b1fa2', '魔': '#4a148c', '毒': '#558b2f', '圣': '#b8860b', '翼': '#4f86c6',
                    '雷': '#c9a227', '幻': '#ab47bc', '怪': '#616161', '风': '#00838f', '灵': '#00897b'
                };
                const typeColor = elemColor[monster.typeName] || 'var(--color-text-primary)';

                // 简化资质名称显示
                const shortAptitude = shortAptitudeMap[aptitudeName] || aptitudeName;

                // 构建资质数值显示（顺序：体力/攻击/防御/法术/抗性/速度）
                // geniusList顺序：攻击[0]/防御[1]/法术[2]/抗性[3]/体力[4]/速度[5]
                let aptitudeDisplay = shortAptitude;
                if (monster.geniusList && monster.geniusList.length >= 6) {
                    const hp = monster.geniusList[4].value;      // 体力
                    const atk = monster.geniusList[0].value;     // 攻击
                    const def = monster.geniusList[1].value;     // 防御
                    const mag = monster.geniusList[2].value;     // 法术
                    const res = monster.geniusList[3].value;     // 抗性
                    const spd = monster.geniusList[5].value;     // 速度
                    aptitudeDisplay = `${shortAptitude} HP${hp}/Công${atk}/Thủ${def}/Pháp${mag}/Kháng${res}/Tốc${spd}`;
                }

                const safeMonsterName = escapeInventoryHtml(monster.name || 'Chưa rõ');
                const safeTypeName = escapeInventoryHtml(monster.typeName || 'Chưa rõ');
                const safeGeniusName = escapeInventoryHtml(geniusName);
                const safeAptitudeName = escapeInventoryHtml(aptitudeName);
                const safeAptitudeDisplay = escapeInventoryHtml(aptitudeDisplay);
                const safeSkillNames = escapeInventoryHtml(skillNames);

                row.innerHTML = `
                    <span style="text-align: center; color: var(--color-text-tertiary); font-variant-numeric: tabular-nums;">${index + 1}</span>
                    <span style="text-align: center; ${nameStyle}" title="${safeMonsterName}">${firstBadge}${safeMonsterName}</span>
                    <span style="text-align: center; color: var(--color-text-tertiary); font-size: 8.5px;">${monster.iid || 0}</span>
                    <span style="text-align: center; color: ${sexColor};">${sexName}</span>
                    <span style="text-align: center;">${monster.level || 1}</span>
                    <span style="text-align: center; color: #d13438; font-variant-numeric: tabular-nums;">${monster.hp || 0}</span>
                    <span style="text-align: center; color: ${typeColor}; font-weight: 500;">${safeTypeName}</span>
                    <span style="text-align: center; color: #8e44ad;">${safeGeniusName}</span>
                    <span style="text-align: center; color: #c26a00; font-size: 8px;" title="${safeAptitudeName}">${safeAptitudeDisplay}</span>
                    <span style="color: var(--color-text-secondary); padding-left: 2px;" title="${safeSkillNames}">${safeSkillNames}</span>
                `;

                listContainer.appendChild(row);
            });
        };

        /**
         * 选择妖怪并显示详情
         */
        window.selectMonster = function(index, renderSelection = true) {
            window.selectedMonsterIndex = index;
            const monsters = window.currentMonsterData.monsters || [];
            const monster = monsters[index];

            if (!monster) return;

            if (renderSelection) window.renderMonsterList(monsters);

            // 更新详情面板
            const detailContainer = document.getElementById('monster-detail');
            if (!detailContainer) return;

            const geniusName = monster.geniusName || geniusNames[monster.geniusType] || 'Cân bằng';
            const aptitudeName = monster.aptitudeName || 'Chưa rõ';
            const isFirst = monster.isfirst === 1;

            // 获取性别
            const sexNames = ['Chưa rõ', 'Cái', 'Đực', 'Không'];
            const sexName = sexNames[monster.sex] || 'Chưa rõ';

            // 构建技能列表
            let skillsHtml = '';
            if (monster.skills && monster.skills.length > 0) {
                monster.skills.forEach(skill => {
                    const safeSkillName = escapeInventoryHtml(skill.name || ('Kỹ năng ' + skill.id));
                    skillsHtml += `<div class="skill-row"><div>${safeSkillName}</div><div>${skill.pp || 0}/${skill.maxPp || 0}</div></div>`;
                });
            } else {
                skillsHtml = '<div class="flat-empty">Không có dữ liệu kỹ năng</div>';
            }

            // 构建灵玉列表
            let symmHtml = '';
            if (monster.symmList && monster.symmList.length > 0) {
                monster.symmList.forEach(symm => {
                    const safeSymmName = escapeInventoryHtml(symm.name || ('Linh Ngọc ' + symm.id));
                    symmHtml += `<span class="mb-chip">${safeSymmName}</span>`;
                });
            } else {
                symmHtml = '<span style="color: var(--color-text-tertiary);">Không</span>';
            }

            const safeMonsterName = escapeInventoryHtml(monster.name || 'Chưa rõ');
            const safeTypeName = escapeInventoryHtml(monster.typeName || 'Chưa rõ');
            const safeGeniusName = escapeInventoryHtml(geniusName);
            const safeAptitudeName = escapeInventoryHtml(aptitudeName);

            const expPct = monster.needExp > 0 ? Math.min(100, Math.round((monster.exp || 0) * 100 / monster.needExp)) : 0;
            detailContainer.innerHTML = `
                <div style="display: flex; align-items: baseline; gap: 4px;">
                    <span style="font-size: 12px; font-weight: 600; overflow: hidden; white-space: nowrap; text-overflow: ellipsis; color: ${isFirst ? 'var(--color-primary)' : 'var(--color-text-primary)'};">${safeMonsterName}</span>
                    ${isFirst ? '<span class="badge badge-success" style="padding: 0 4px; font-size: 8px;">Ra đầu</span>' : ''}
                    <span style="margin-left: auto; flex: none; font-size: 8.5px; color: var(--color-text-tertiary);">Lv${monster.level || 1}</span>
                </div>
                <div style="display: flex; gap: 4px; font-size: 8.5px; color: var(--color-text-tertiary); white-space: nowrap; overflow: hidden;">
                    <span style="overflow: hidden; text-overflow: ellipsis;">${safeTypeName} · ${sexName} · ${safeGeniusName} · ${safeAptitudeName}</span>
                    <span style="margin-left: auto; flex: none; font-variant-numeric: tabular-nums;">EXP ${expPct}%</span>
                </div>
                <div style="margin-top: 1px; font-size: 8px; color: var(--color-text-tertiary); font-variant-numeric: tabular-nums; opacity: 0.85;">
                    ID ${monster.iid || 0} / ${monster.id || 0}
                </div>

                <div class="mb-sec">Thuộc tính cơ bản</div>
                <div class="mb-kv three">
                    <div><span class="bp-k">Máu</span><span class="bp-v" style="color: #d13438;">${monster.hp || 0}</span></div>
                    <div><span class="bp-k">Tấn công</span><span class="bp-v" style="color: #c26a00;">${monster.attack || 0}</span></div>
                    <div><span class="bp-k">Phòng thủ</span><span class="bp-v" style="color: #2f6fb5;">${monster.defence || 0}</span></div>
                    <div><span class="bp-k">Pháp thuật</span><span class="bp-v" style="color: #8e44ad;">${monster.magic || 0}</span></div>
                    <div><span class="bp-k">Kháng tính</span><span class="bp-v" style="color: #12876f;">${monster.resistance || 0}</span></div>
                    <div><span class="bp-k">Tốc độ</span><span class="bp-v" style="color: #2e7d32;">${monster.speed || 0}</span></div>
                </div>


                <div class="mb-sec">Tư chất · ${safeAptitudeName}</div>
                <div class="mb-kv three">
                    ${(() => {
                        if (!monster.geniusList || monster.geniusList.length === 0) return '<div style="color: var(--color-text-tertiary);">Không có dữ liệu tư chất</div>';
                        const starColors = ['', '#9e9e9e', '#4caf50', '#2196f3', '#9c27b0', '#ff9800'];
                        // geniusList顺序：攻击[0]/防御[1]/法术[2]/抗性[3]/体力[4]/速度[5]
                        // 显示顺序：体力/攻击/防御/法术/抗性/速度
                        const displayOrder = [4, 0, 1, 2, 3, 5];
                        return displayOrder.map(idx => {
                            const g = monster.geniusList[idx];
                            const level = g.level - 1; // 星级1-5（减1）
                            const safeStatName = escapeInventoryHtml(g.name);
                            return `<div title="${safeStatName} Lv${g.level}">
                                <span class="bp-k">${safeStatName}</span>
                                <span class="bp-v" style="color: ${starColors[level] || 'var(--color-text-primary)'};">${g.value}</span>
                            </div>`;
                        }).join('');
                    })()}
                </div>

                <div class="mb-sec">Kỹ năng <span style="margin-left: auto;">${monster.skills ? monster.skills.length : 0} chiêu</span></div>
                ${skillsHtml}

                <div class="mb-sec">Linh Ngọc <span style="margin-left: auto;">${monster.symmList ? monster.symmList.length : 0} viên</span></div>
                <div style="display: flex; flex-wrap: wrap;">${symmHtml}</div>
            `;        };

        /**
         * 刷新妖怪列表（发送封包请求）
         */
        window.queryMonsters = function() {
            if (window.chrome && window.chrome.webview) {
                window.chrome.webview.postMessage({
                    type: 'query_monsters'
                });
            }
        };

        // ============== 道具功能 ==============
        window.selectedItemId = 0;      // 当前选中的道具ID
        window.selectedItemName = '';   // 当前选中的道具名称
        window.itemCountMap = {};       // 道具数量映射表

        /**
         * 刷新背包物品
         */
        window.refreshPackItems = function() {
            if (window.chrome && window.chrome.webview) {
                window.chrome.webview.postMessage({
                    type: 'refresh_pack_items'
                });
                window.updateHelperText('Đang làm mới túi đồ...');
            }
        };

        /**
         * 更新道具数量显示
         * @param {Object} items - 道具数量对象 {itemId: count, ...}
         */
        window.updateItemCounts = function(items) {
            window.itemCountMap = items || {};
            // 更新每个按钮上的数量显示
            document.querySelectorAll('.item-count').forEach(el => {
                var itemId = el.getAttribute('data-id');
                var count = window.itemCountMap[itemId] || 0;
                el.textContent = '(' + count + ')';
                // 数量为0时变红提醒
                if (count === 0) {
                    el.style.color = '#e53935';
                } else {
                    el.style.color = '';
                }
            });
        };

        /**
         * 选择道具
         * @param {number} itemId - 道具ID
         * @param {string} itemName - 道具名称
         * @param {number} value - 道具效果值
         * @param {string} type - 道具类型 ('hp' 或 'mp')
         */
        window.selectItem = function(itemId, itemName, value, type) {
            window.selectedItemId = itemId;
            window.selectedItemName = itemName;

            // 更新按钮选中状态
            document.querySelectorAll('.item-btn').forEach(btn => btn.classList.remove('selected'));
            const currentBtn = document.querySelector('.item-btn[data-id="' + itemId + '"]');
            if (currentBtn) currentBtn.classList.add('selected');

            var typeText = type === 'mp' ? 'PP' : 'HP';
            var valueColor = type === 'mp' ? '#0078d4' : '#d13438';

            // 更新选中提示
            const hintEl = document.getElementById('selected-item-hint');
            if (hintEl) {
                hintEl.innerHTML = '<span style="color: var(--color-primary);">✓</span> ' + escapeInventoryHtml(itemName) +
                    ' <span style="color: ' + valueColor + ';">+' + escapeInventoryHtml(value) + typeText + '</span>';
            }

            window.updateHelperText('Đã chọn: ' + itemName + ' (Hiệu ứng: +' + value + typeText + ')');
        };

        /**
         * 购买选中的道具
         */
        window.buySelectedItem = function() {
            if (!window.selectedItemId) {
                window.updateHelperText('Vui lòng chọn vật phẩm cần mua trước');
                return;
            }

            const countInput = document.getElementById('item-count-input');
            const rawCount = countInput ? countInput.value.trim() : '';
            const count = Number(rawCount);
            if (!/^[0-9]+$/.test(rawCount) || !Number.isSafeInteger(count) || count < 1 || count > 99) {
                window.updateHelperText('Vui lòng nhập số lượng nguyên từ 1–99');
                return;
            }

            if (window.chrome && window.chrome.webview) {
                window.chrome.webview.postMessage({
                    type: 'buy_item',
                    itemId: window.selectedItemId,
                    count: count
                });
                window.updateHelperText('Đang mua: ' + window.selectedItemName + ' x' + count);
            }
        };

        /**
         * 使用选中的道具（战斗中）
         */
        window.useSelectedItem = function() {
            if (!window.selectedItemId) {
                window.updateHelperText('Vui lòng chọn vật phẩm cần dùng trước');
                return;
            }

            if (window.chrome && window.chrome.webview) {
                window.chrome.webview.postMessage({
                    type: 'use_item',
                    itemId: window.selectedItemId
                });
                window.updateHelperText('Đang dùng: ' + window.selectedItemName);
            }
        };
